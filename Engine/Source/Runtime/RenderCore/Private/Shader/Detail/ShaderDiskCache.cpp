#include "Shader/Detail/ShaderDiskCache.h"

#include "Macro.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <process.h>
#include <set>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace DSM::ShaderCacheDetail {
    namespace {
        constexpr std::array<uint8_t, 8> kArtifactMagic{
            'D', 'S', 'M', 'D', 'X', 'I', 'L', '2'
        };
        constexpr std::array<uint8_t, 8> kManifestMagic{
            'D', 'S', 'M', 'M', 'A', 'N', 'I', 'F'
        };
        constexpr uint32_t kDiskFormatVersion = kShaderCacheFormatVersion;
        constexpr uint64_t kMaxManifestPayloadSize = 4ull * 1024ull * 1024ull;
        constexpr size_t kMaxVirtualPathLength = 4096;
        constexpr uint32_t kMaxDependencyCount = 65536;
        constexpr auto kTempGraceDuration = std::chrono::hours(24);
        constexpr auto kOrphanGraceDuration = std::chrono::hours(24);
        constexpr uint64_t kHighWatermarkPercent = 90;
        constexpr uint64_t kLowWatermarkPercent = 75;

        std::atomic<uint64_t> s_TempFileCounter{ 0 };

#pragma pack(push, 1)
        struct ArtifactHeader
        {
            std::array<uint8_t, 8> magic{};
            uint32_t formatVersion = kDiskFormatVersion;
            uint32_t reserved = 0;
            uint64_t keyLow = 0;
            uint64_t keyHigh = 0;
            uint64_t payloadSize = 0;
            uint64_t checksumLow = 0;
            uint64_t checksumHigh = 0;
        };

        struct ManifestHeader
        {
            std::array<uint8_t, 8> magic{};
            uint32_t formatVersion = kDiskFormatVersion;
            uint32_t reserved = 0;
            uint64_t rootLow = 0;
            uint64_t rootHigh = 0;
            uint64_t compileLow = 0;
            uint64_t compileHigh = 0;
            uint64_t payloadSize = 0;
            uint64_t checksumLow = 0;
            uint64_t checksumHigh = 0;
            uint32_t dependencyCount = 0;
            uint32_t reserved2 = 0;
        };
#pragma pack(pop)

        static_assert(sizeof(ArtifactHeader) == 56);
        static_assert(sizeof(ManifestHeader) == 80);

        struct ScopedHandle
        {
            HANDLE value = INVALID_HANDLE_VALUE;
            bool deleteAccess = false;

            ScopedHandle() = default;
            ScopedHandle(HANDLE handle, bool canDelete)
                : value(handle), deleteAccess(canDelete) {}
            ~ScopedHandle()
            {
                if (value != INVALID_HANDLE_VALUE) {
                    CloseHandle(value);
                }
            }

            ScopedHandle(const ScopedHandle&) = delete;
            ScopedHandle& operator=(const ScopedHandle&) = delete;
        };

        struct FileInfo
        {
            std::filesystem::path path{};
            uint64_t size = 0;
            std::filesystem::file_time_type writeTime{};
        };

        struct LoadedManifest
        {
            FileInfo file{};
            ShaderDependencyManifest manifest{};
        };

        ShaderDiskCacheError MakeError(
            const std::filesystem::path& path,
            std::string message)
        {
            return ShaderDiskCacheError{
                .path = path,
                .message = std::move(message)
            };
        }

        StableHash128 ComputeChecksum(std::span<const uint8_t> bytes)
        {
            StableHasher128 hasher{};
            hasher.WriteBytes(bytes.data(), bytes.size());
            return hasher.Finish();
        }

        void Warn(
            const std::filesystem::path& path,
            std::string_view reason)
        {
            if (GetGlobalLogSystem() != nullptr) {
                DSM_CORE_WARN("{} Shader 缓存: {}", reason, path.string());
            }
            else {
                std::fprintf(
                    stderr,
                    "%.*s Shader 缓存: %s\n",
                    static_cast<int>(reason.size()),
                    reason.data(),
                    path.string().c_str());
            }
        }

        std::filesystem::path ArtifactPath(
            const std::filesystem::path& cacheRoot,
            StableHash128 hash)
        {
            const std::string hex = hash.ToHex();
            return cacheRoot / "artifacts" / hex.substr(0, 2) / (hex + ".dxil");
        }

        std::filesystem::path ManifestPath(
            const std::filesystem::path& cacheRoot,
            StableHash128 hash)
        {
            const std::string hex = hash.ToHex();
            return cacheRoot / "manifests" / hex.substr(0, 2) / (hex + ".manifest");
        }

        ScopedHandle OpenReadHandle(
            const std::filesystem::path& path,
            bool allowDelete,
            DWORD& error,
            bool& deleteAccess)
        {
            constexpr DWORD kShareMode =
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
            DWORD access = GENERIC_READ | (allowDelete ? DELETE : 0);
            HANDLE handle = CreateFileW(
                path.c_str(),
                access,
                kShareMode,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);
            deleteAccess = allowDelete;
            error = handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;

            if (handle == INVALID_HANDLE_VALUE && allowDelete &&
                (error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION)) {
                handle = CreateFileW(
                    path.c_str(),
                    GENERIC_READ,
                    kShareMode,
                    nullptr,
                    OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL,
                    nullptr);
                deleteAccess = false;
                error = handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
            }
            return ScopedHandle{ handle, deleteAccess };
        }

        bool IsNotFoundError(DWORD error) noexcept
        {
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        }

        bool ReadExact(HANDLE handle, void* data, size_t size)
        {
            auto* output = static_cast<uint8_t*>(data);
            size_t offset = 0;
            while (offset < size) {
                const DWORD request = static_cast<DWORD>(
                    std::min<size_t>(size - offset, std::numeric_limits<DWORD>::max()));
                DWORD read = 0;
                if (!ReadFile(handle, output + offset, request, &read, nullptr)) {
                    return false;
                }
                if (read == 0) {
                    return false;
                }
                offset += read;
            }
            return true;
        }

        void MarkDelete(ScopedHandle& handle)
        {
            if (handle.value == INVALID_HANDLE_VALUE || !handle.deleteAccess) {
                return;
            }
            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            SetFileInformationByHandle(
                handle.value,
                FileDispositionInfo,
                &disposition,
                sizeof(disposition));
        }

        bool SafeDeletePath(const std::filesystem::path& path)
        {
            HANDLE handle = CreateFileW(
                path.c_str(),
                DELETE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                return false;
            }
            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            const BOOL result = SetFileInformationByHandle(
                handle,
                FileDispositionInfo,
                &disposition,
                sizeof(disposition));
            CloseHandle(handle);
            return result != FALSE;
        }

        void TouchFile(const std::filesystem::path& path)
        {
            std::error_code error;
            std::filesystem::last_write_time(
                path,
                std::filesystem::file_time_type::clock::now(),
                error);
        }

        std::filesystem::path MakeTempPath(const std::filesystem::path& target)
        {
            const uint64_t sequence =
                s_TempFileCounter.fetch_add(1, std::memory_order_relaxed);
            const ULONGLONG ticks = GetTickCount64();
            return target.parent_path() /
                (target.filename().string() + ".tmp-" +
                    std::to_string(static_cast<unsigned long>(_getpid())) + "-" +
                    std::to_string(sequence) + "-" + std::to_string(ticks));
        }

        std::expected<void, ShaderDiskCacheError> StoreFile(
            const std::filesystem::path& target,
            std::span<const uint8_t> headerBytes,
            std::span<const uint8_t> payloadBytes,
            bool replaceExisting)
        {
            std::error_code error;
            std::filesystem::create_directories(target.parent_path(), error);
            if (error) {
                return std::unexpected(MakeError(
                    target, "创建 Shader 缓存目录失败: " + error.message()));
            }

            if (!replaceExisting) {
                const bool targetExists = std::filesystem::exists(target, error);
                if (error) {
                    return std::unexpected(MakeError(
                        target, "检查 Shader 缓存文件失败: " + error.message()));
                }
                if (targetExists) {
                    return {};
                }
            }

            const auto tempPath = MakeTempPath(target);
            std::ofstream output{
                tempPath, std::ios::binary | std::ios::trunc
            };
            if (!output) {
                return std::unexpected(MakeError(
                    tempPath, "创建 Shader 缓存临时文件失败"));
            }
            output.write(
                reinterpret_cast<const char*>(headerBytes.data()),
                static_cast<std::streamsize>(headerBytes.size()));
            output.write(
                reinterpret_cast<const char*>(payloadBytes.data()),
                static_cast<std::streamsize>(payloadBytes.size()));
            output.flush();
            if (!output) {
                output.close();
                std::filesystem::remove(tempPath, error);
                return std::unexpected(MakeError(
                    tempPath, "写入 Shader 缓存临时文件失败"));
            }
            output.close();
            if (!output) {
                std::filesystem::remove(tempPath, error);
                return std::unexpected(MakeError(
                    tempPath, "关闭 Shader 缓存临时文件失败"));
            }

            DWORD flags = MOVEFILE_WRITE_THROUGH;
            if (replaceExisting) {
                flags |= MOVEFILE_REPLACE_EXISTING;
            }
            if (MoveFileExW(tempPath.c_str(), target.c_str(), flags)) {
                return {};
            }

            const DWORD moveError = GetLastError();
            std::filesystem::remove(tempPath, error);
            if (!replaceExisting &&
                (moveError == ERROR_ALREADY_EXISTS || moveError == ERROR_FILE_EXISTS)) {
                return {};
            }
            return std::unexpected(MakeError(
                target,
                "原子发布 Shader 缓存失败: Windows 错误 " +
                    std::to_string(moveError)));
        }

        template <typename T>
        void AppendBytes(std::vector<uint8_t>& output, const T& value)
        {
            const auto* begin = reinterpret_cast<const uint8_t*>(&value);
            output.insert(output.end(), begin, begin + sizeof(T));
        }

        template <typename T>
        bool ReadBytes(
            std::span<const uint8_t> input,
            size_t& offset,
            T& value)
        {
            if (offset > input.size() || input.size() - offset < sizeof(T)) {
                return false;
            }
            std::memcpy(&value, input.data() + offset, sizeof(T));
            offset += sizeof(T);
            return true;
        }

        bool EncodeManifestPayload(
            const ShaderDependencyManifest& manifest,
            std::vector<uint8_t>& payload,
            std::string& error)
        {
            ShaderDependencyList dependencies = manifest.dependencies;
            std::sort(
                dependencies.begin(),
                dependencies.end(),
                [](const auto& left, const auto& right) {
                    return left.virtualPath < right.virtualPath;
                });
            for (size_t index = 1; index < dependencies.size(); ++index) {
                if (dependencies[index - 1].virtualPath ==
                    dependencies[index].virtualPath) {
                    error = "依赖清单包含重复虚拟路径";
                    return false;
                }
            }
            if (dependencies.empty() ||
                dependencies.size() > kMaxDependencyCount) {
                error = "依赖清单条目数量无效";
                return false;
            }

            payload.clear();
            for (const auto& entry : dependencies) {
                if (entry.virtualPath.empty() ||
                    entry.virtualPath.size() > kMaxVirtualPathLength ||
                    entry.virtualPath.find('\0') != std::string::npos) {
                    error = "依赖清单虚拟路径无效";
                    return false;
                }
                const uint32_t pathSize =
                    static_cast<uint32_t>(entry.virtualPath.size());
                AppendBytes(payload, pathSize);
                AppendBytes(payload, entry.byteSize);
                AppendBytes(payload, entry.contentHash.low);
                AppendBytes(payload, entry.contentHash.high);
                payload.insert(
                    payload.end(),
                    entry.virtualPath.begin(),
                    entry.virtualPath.end());
                if (payload.size() > kMaxManifestPayloadSize) {
                    error = "依赖清单超过大小上限";
                    return false;
                }
            }
            return true;
        }

        bool DecodeManifestPayload(
            std::span<const uint8_t> payload,
            uint32_t dependencyCount,
            ShaderDependencyList& dependencies)
        {
            if (dependencyCount == 0 || dependencyCount > kMaxDependencyCount) {
                return false;
            }
            dependencies.clear();
            dependencies.reserve(dependencyCount);
            size_t offset = 0;
            std::string previousPath{};
            for (uint32_t index = 0; index < dependencyCount; ++index) {
                uint32_t pathSize = 0;
                uint64_t byteSize = 0;
                uint64_t hashLow = 0;
                uint64_t hashHigh = 0;
                if (!ReadBytes(payload, offset, pathSize) ||
                    !ReadBytes(payload, offset, byteSize) ||
                    !ReadBytes(payload, offset, hashLow) ||
                    !ReadBytes(payload, offset, hashHigh)) {
                    return false;
                }
                if (pathSize == 0 || pathSize > kMaxVirtualPathLength ||
                    offset > payload.size() ||
                    payload.size() - offset < pathSize) {
                    return false;
                }
                std::string virtualPath{
                    reinterpret_cast<const char*>(payload.data() + offset),
                    pathSize
                };
                offset += pathSize;
                if (virtualPath.find('\0') != std::string::npos ||
                    (!previousPath.empty() && virtualPath <= previousPath)) {
                    return false;
                }
                previousPath = virtualPath;
                dependencies.push_back(ShaderDependencyEntry{
                    .virtualPath = std::move(virtualPath),
                    .byteSize = byteSize,
                    .contentHash = StableHash128{ hashLow, hashHigh }
                });
            }
            return offset == payload.size();
        }

        std::expected<
            std::optional<ShaderDependencyManifest>,
            ShaderDiskCacheError>
        ReadManifestFile(
            const std::filesystem::path& path,
            StableHash128 expectedRootHash,
            bool touch)
        {
            DWORD openError = ERROR_SUCCESS;
            bool deleteAccess = false;
            ScopedHandle file = OpenReadHandle(path, true, openError, deleteAccess);
            if (file.value == INVALID_HANDLE_VALUE) {
                if (IsNotFoundError(openError)) {
                    return std::optional<ShaderDependencyManifest>{};
                }
                return std::unexpected(MakeError(
                    path,
                    "打开依赖清单失败: Windows 错误 " +
                        std::to_string(openError)));
            }

            LARGE_INTEGER fileSize{};
            if (!GetFileSizeEx(file.value, &fileSize) || fileSize.QuadPart < 0) {
                return std::unexpected(MakeError(path, "读取依赖清单大小失败"));
            }
            const uint64_t size = static_cast<uint64_t>(fileSize.QuadPart);
            if (size < sizeof(ManifestHeader) ||
                size > sizeof(ManifestHeader) + kMaxManifestPayloadSize) {
                MarkDelete(file);
                Warn(path, "依赖清单大小无效，已标记删除");
                return std::optional<ShaderDependencyManifest>{};
            }

            ManifestHeader header{};
            if (!ReadExact(file.value, &header, sizeof(header))) {
                return std::unexpected(MakeError(path, "读取依赖清单头失败"));
            }
            const bool headerValid =
                header.magic == kManifestMagic &&
                header.formatVersion == kDiskFormatVersion &&
                header.reserved == 0 &&
                header.reserved2 == 0 &&
                header.rootLow == expectedRootHash.low &&
                header.rootHigh == expectedRootHash.high &&
                header.payloadSize > 0 &&
                header.payloadSize <= kMaxManifestPayloadSize &&
                size == sizeof(ManifestHeader) + header.payloadSize;
            if (!headerValid) {
                MarkDelete(file);
                Warn(path, "依赖清单头无效，已标记删除");
                return std::optional<ShaderDependencyManifest>{};
            }

            std::vector<uint8_t> payload(static_cast<size_t>(header.payloadSize));
            if (!ReadExact(file.value, payload.data(), payload.size())) {
                return std::unexpected(MakeError(path, "读取依赖清单内容失败"));
            }
            const StableHash128 checksum = ComputeChecksum(payload);
            if (checksum.low != header.checksumLow ||
                checksum.high != header.checksumHigh) {
                MarkDelete(file);
                Warn(path, "依赖清单 checksum 不匹配，已标记删除");
                return std::optional<ShaderDependencyManifest>{};
            }

            ShaderDependencyList dependencies{};
            if (!DecodeManifestPayload(
                    payload, header.dependencyCount, dependencies)) {
                MarkDelete(file);
                Warn(path, "依赖清单内容损坏，已标记删除");
                return std::optional<ShaderDependencyManifest>{};
            }

            if (touch) {
                TouchFile(path);
            }
            return std::optional<ShaderDependencyManifest>{
                std::in_place,
                ShaderDependencyManifest{
                    .formatVersion = header.formatVersion,
                    .rootRequestHash = StableHash128{ header.rootLow, header.rootHigh },
                    .compileKeyHash = StableHash128{ header.compileLow, header.compileHigh },
                    .dependencies = std::move(dependencies)
                }
            };
        }

        bool IsHexCharacter(char value) noexcept
        {
            return (value >= '0' && value <= '9') ||
                (value >= 'a' && value <= 'f') ||
                (value >= 'A' && value <= 'F');
        }

        bool IsHexPrefix32(std::string_view value) noexcept
        {
            if (value.size() < 32) {
                return false;
            }
            for (size_t index = 0; index < 32; ++index) {
                if (!IsHexCharacter(value[index])) {
                    return false;
                }
            }
            return true;
        }

        bool IsLegacyArtifactName(std::string_view name) noexcept
        {
            return name.size() == 37 &&
                IsHexPrefix32(name) &&
                name.ends_with(".dxil");
        }

        bool IsLegacyTempName(std::string_view name) noexcept
        {
            return name.size() > 40 &&
                IsHexPrefix32(name) &&
                name.substr(32).starts_with(".dxil.tmp-");
        }

        bool IsTempName(std::string_view name) noexcept
        {
            return name.find(".tmp-") != std::string_view::npos;
        }

        std::optional<StableHash128> ParseHashFromFilename(
            std::string_view name,
            std::string_view suffix)
        {
            if (name.size() != 32 + suffix.size() ||
                !name.ends_with(suffix) ||
                !IsHexPrefix32(name)) {
                return std::nullopt;
            }
            uint64_t high = 0;
            uint64_t low = 0;
            const auto nibble = [](char value) -> uint64_t {
                if (value >= '0' && value <= '9') {
                    return static_cast<uint64_t>(value - '0');
                }
                if (value >= 'a' && value <= 'f') {
                    return static_cast<uint64_t>(value - 'a' + 10);
                }
                return static_cast<uint64_t>(value - 'A' + 10);
            };
            for (size_t index = 0; index < 16; ++index) {
                high = (high << 4) | nibble(name[index]);
                low = (low << 4) | nibble(name[index + 16]);
            }
            return StableHash128{ low, high };
        }

        bool AgeExceeds(
            std::filesystem::file_time_type writeTime,
            std::filesystem::file_time_type now,
            std::chrono::hours threshold)
        {
            return now - writeTime > threshold;
        }

        std::vector<FileInfo> CollectFiles(
            const std::filesystem::path& directory)
        {
            std::vector<FileInfo> files{};
            std::error_code error;
            if (!std::filesystem::is_directory(directory, error) || error) {
                return files;
            }

            for (std::filesystem::recursive_directory_iterator iterator{
                     directory,
                     std::filesystem::directory_options::skip_permission_denied,
                     error},
                 end{};
                 iterator != end;
                 iterator.increment(error)) {
                if (error) {
                    error.clear();
                    continue;
                }
                std::error_code entryError;
                if (!iterator->is_regular_file(entryError) || entryError) {
                    continue;
                }
                const uint64_t size = iterator->file_size(entryError);
                if (entryError) {
                    continue;
                }
                const auto writeTime = iterator->last_write_time(entryError);
                if (entryError) {
                    continue;
                }
                files.push_back(FileInfo{
                    .path = iterator->path(),
                    .size = size,
                    .writeTime = writeTime
                });
            }
            return files;
        }

        void CleanExpiredTemps(
            const std::filesystem::path& directory,
            std::filesystem::file_time_type now)
        {
            for (const FileInfo& file : CollectFiles(directory)) {
                if (IsTempName(file.path.filename().string()) &&
                    AgeExceeds(file.writeTime, now, kTempGraceDuration)) {
                    SafeDeletePath(file.path);
                }
            }
        }

        void CleanLegacyRoot(
            const std::filesystem::path& cacheRoot,
            std::filesystem::file_time_type now)
        {
            std::error_code error;
            if (!std::filesystem::is_directory(cacheRoot, error) || error) {
                return;
            }
            for (std::filesystem::directory_iterator iterator{
                     cacheRoot,
                     std::filesystem::directory_options::skip_permission_denied,
                     error},
                 end{};
                 iterator != end;
                 iterator.increment(error)) {
                if (error) {
                    error.clear();
                    continue;
                }
                std::error_code entryError;
                if (!iterator->is_regular_file(entryError) || entryError) {
                    continue;
                }
                const std::string name = iterator->path().filename().string();
                if (IsLegacyArtifactName(name)) {
                    SafeDeletePath(iterator->path());
                    continue;
                }
                if (IsLegacyTempName(name)) {
                    const auto writeTime = iterator->last_write_time(entryError);
                    if (!entryError &&
                        AgeExceeds(writeTime, now, kTempGraceDuration)) {
                        SafeDeletePath(iterator->path());
                    }
                }
            }
        }

        uint64_t PercentOf(uint64_t value, uint64_t percent)
        {
            return (value / 100) * percent +
                ((value % 100) * percent) / 100;
        }

        uint64_t DirectorySummaryBytes(const std::vector<FileInfo>& files)
        {
            uint64_t total = 0;
            for (const auto& file : files) {
                if (total > std::numeric_limits<uint64_t>::max() - file.size) {
                    return std::numeric_limits<uint64_t>::max();
                }
                total += file.size;
            }
            return total;
        }
    }

    std::filesystem::path ShaderDiskCache::ResolveArtifactPath(
        const std::filesystem::path& cacheRoot,
        const StableHash128& compileKeyHash) const
    {
        return ArtifactPath(cacheRoot, compileKeyHash);
    }

    std::filesystem::path ShaderDiskCache::ResolveManifestPath(
        const std::filesystem::path& cacheRoot,
        const StableHash128& rootRequestHash) const
    {
        return ManifestPath(cacheRoot, rootRequestHash);
    }

    std::expected<std::optional<ShaderByteCode>, ShaderDiskCacheError>
    ShaderDiskCache::LoadArtifact(
        const ShaderDiskCacheTarget& target,
        const ShaderCompileKey& key) const
    {
        if (!target.IsValid()) {
            return std::optional<ShaderByteCode>{};
        }
        const StableHash128 keyHash = ComputeShaderCompileKeyHash(key);
        const auto path = ArtifactPath(target.cacheRoot, keyHash);

        DWORD openError = ERROR_SUCCESS;
        bool deleteAccess = false;
        ScopedHandle file = OpenReadHandle(path, true, openError, deleteAccess);
        if (file.value == INVALID_HANDLE_VALUE) {
            if (IsNotFoundError(openError)) {
                return std::optional<ShaderByteCode>{};
            }
            return std::unexpected(MakeError(
                path,
                "打开 Shader 产物失败: Windows 错误 " +
                    std::to_string(openError)));
        }

        LARGE_INTEGER fileSize{};
        if (!GetFileSizeEx(file.value, &fileSize) || fileSize.QuadPart < 0) {
            return std::unexpected(MakeError(path, "读取 Shader 产物大小失败"));
        }
        const uint64_t size = static_cast<uint64_t>(fileSize.QuadPart);
        if (size < sizeof(ArtifactHeader) ||
            size > sizeof(ArtifactHeader) + target.maxEntryBytes) {
            MarkDelete(file);
            Warn(path, "Shader 产物大小无效，已标记删除");
            return std::optional<ShaderByteCode>{};
        }

        ArtifactHeader header{};
        if (!ReadExact(file.value, &header, sizeof(header))) {
            return std::unexpected(MakeError(path, "读取 Shader 产物头失败"));
        }
        const bool headerValid =
            header.magic == kArtifactMagic &&
            header.formatVersion == kDiskFormatVersion &&
            header.reserved == 0 &&
            header.keyLow == keyHash.low &&
            header.keyHigh == keyHash.high &&
            header.payloadSize > 0 &&
            header.payloadSize <= target.maxEntryBytes &&
            size == sizeof(ArtifactHeader) + header.payloadSize;
        if (!headerValid) {
            MarkDelete(file);
            Warn(path, "Shader 产物头无效，已标记删除");
            return std::optional<ShaderByteCode>{};
        }

        std::vector<uint8_t> bytes(static_cast<size_t>(header.payloadSize));
        if (!ReadExact(file.value, bytes.data(), bytes.size())) {
            return std::unexpected(MakeError(path, "读取 Shader 产物内容失败"));
        }
        const StableHash128 checksum = ComputeChecksum(bytes);
        if (checksum.low != header.checksumLow ||
            checksum.high != header.checksumHigh) {
            MarkDelete(file);
            Warn(path, "Shader 产物 checksum 不匹配，已标记删除");
            return std::optional<ShaderByteCode>{};
        }

        TouchFile(path);
        return std::optional<ShaderByteCode>{
            std::in_place,
            key.desc,
            std::move(bytes)
        };
    }

    std::expected<void, ShaderDiskCacheError>
    ShaderDiskCache::StoreArtifact(
        const ShaderDiskCacheTarget& target,
        const ShaderCompileKey& key,
        std::span<const uint8_t> byteCode) const
    {
        if (!target.IsValid()) {
            return std::unexpected(MakeError(
                target.cacheRoot, "Shader 磁盘缓存目标不可用"));
        }
        if (byteCode.empty()) {
            return std::unexpected(MakeError(
                target.cacheRoot, "拒绝写入空 Shader 字节码"));
        }
        if (byteCode.size() > target.maxEntryBytes) {
            return std::unexpected(MakeError(
                target.cacheRoot, "Shader 字节码超过单条缓存上限"));
        }

        const StableHash128 keyHash = ComputeShaderCompileKeyHash(key);
        const auto path = ArtifactPath(target.cacheRoot, keyHash);
        ArtifactHeader header{};
        header.magic = kArtifactMagic;
        header.keyLow = keyHash.low;
        header.keyHigh = keyHash.high;
        header.payloadSize = byteCode.size();
        const StableHash128 checksum = ComputeChecksum(byteCode);
        header.checksumLow = checksum.low;
        header.checksumHigh = checksum.high;

        std::array<uint8_t, sizeof(ArtifactHeader)> headerBytes{};
        std::memcpy(headerBytes.data(), &header, sizeof(header));
        return StoreFile(path, headerBytes, byteCode, false);
    }

    std::expected<
        std::optional<ShaderDependencyManifest>,
        ShaderDiskCacheError>
    ShaderDiskCache::LoadManifest(
        const ShaderDiskCacheTarget& target,
        const StableHash128& rootRequestHash) const
    {
        if (!target.IsValid()) {
            return std::optional<ShaderDependencyManifest>{};
        }
        return ReadManifestFile(
            ManifestPath(target.cacheRoot, rootRequestHash),
            rootRequestHash,
            true);
    }

    std::expected<void, ShaderDiskCacheError>
    ShaderDiskCache::StoreManifest(
        const ShaderDiskCacheTarget& target,
        const ShaderDependencyManifest& manifest) const
    {
        if (!target.IsValid()) {
            return std::unexpected(MakeError(
                target.cacheRoot, "Shader 磁盘缓存目标不可用"));
        }
        if (manifest.formatVersion != kDiskFormatVersion) {
            return std::unexpected(MakeError(
                target.cacheRoot, "依赖清单格式版本不匹配"));
        }

        std::vector<uint8_t> payload{};
        std::string encodeError{};
        if (!EncodeManifestPayload(manifest, payload, encodeError)) {
            return std::unexpected(MakeError(target.cacheRoot, std::move(encodeError)));
        }

        const StableHash128 checksum = ComputeChecksum(payload);
        ManifestHeader header{};
        header.magic = kManifestMagic;
        header.rootLow = manifest.rootRequestHash.low;
        header.rootHigh = manifest.rootRequestHash.high;
        header.compileLow = manifest.compileKeyHash.low;
        header.compileHigh = manifest.compileKeyHash.high;
        header.payloadSize = payload.size();
        header.checksumLow = checksum.low;
        header.checksumHigh = checksum.high;
        header.dependencyCount = static_cast<uint32_t>(manifest.dependencies.size());

        std::array<uint8_t, sizeof(ManifestHeader)> headerBytes{};
        std::memcpy(headerBytes.data(), &header, sizeof(header));
        const auto path = ManifestPath(
            target.cacheRoot, manifest.rootRequestHash);
        return StoreFile(path, headerBytes, payload, true);
    }

    uint64_t ShaderDiskCache::Maintain(const ShaderDiskCacheTarget& target) const
    {
        if (!target.IsValid()) {
            return 0;
        }

        const auto now = std::filesystem::file_time_type::clock::now();
        const auto artifactsDirectory = target.cacheRoot / "artifacts";
        const auto manifestsDirectory = target.cacheRoot / "manifests";

        CleanLegacyRoot(target.cacheRoot, now);
        CleanExpiredTemps(artifactsDirectory, now);
        CleanExpiredTemps(manifestsDirectory, now);

        std::vector<LoadedManifest> validManifests{};
        for (const FileInfo& file : CollectFiles(manifestsDirectory)) {
            const auto hash = ParseHashFromFilename(
                file.path.filename().string(), ".manifest");
            if (!hash) {
                continue;
            }
            auto loaded = ReadManifestFile(file.path, *hash, false);
            if (!loaded || !*loaded) {
                continue;
            }
            validManifests.push_back(LoadedManifest{
                .file = file,
                .manifest = std::move(**loaded)
            });
        }

        std::unordered_set<std::string> referencedArtifacts{};
        for (const auto& loaded : validManifests) {
            referencedArtifacts.insert(
                loaded.manifest.compileKeyHash.ToHex());
            const auto artifactPath = ArtifactPath(
                target.cacheRoot, loaded.manifest.compileKeyHash);
            std::error_code error;
            const bool artifactExists =
                std::filesystem::is_regular_file(artifactPath, error) && !error;
            if (!artifactExists &&
                AgeExceeds(loaded.file.writeTime, now, kOrphanGraceDuration)) {
                SafeDeletePath(loaded.file.path);
            }
        }

        for (const FileInfo& file : CollectFiles(artifactsDirectory)) {
            const std::string name = file.path.filename().string();
            if (IsTempName(name)) {
                continue;
            }
            const auto hash = ParseHashFromFilename(name, ".dxil");
            if (!hash) {
                continue;
            }
            if (!referencedArtifacts.contains(hash->ToHex()) &&
                AgeExceeds(file.writeTime, now, kOrphanGraceDuration)) {
                SafeDeletePath(file.path);
            }
        }

        std::unordered_map<std::string, std::vector<FileInfo>> manifestsByCompile{};
        for (const FileInfo& file : CollectFiles(manifestsDirectory)) {
            if (IsTempName(file.path.filename().string())) {
                continue;
            }
            const auto rootHash = ParseHashFromFilename(
                file.path.filename().string(), ".manifest");
            if (!rootHash) {
                continue;
            }
            auto loaded = ReadManifestFile(file.path, *rootHash, false);
            if (!loaded || !*loaded) {
                continue;
            }
            const std::string compileHex = (*loaded)->compileKeyHash.ToHex();
            manifestsByCompile[compileHex].push_back(file);
        }

        auto artifacts = CollectFiles(artifactsDirectory);
        artifacts.erase(
            std::remove_if(
                artifacts.begin(),
                artifacts.end(),
                [](const FileInfo& file) {
                    const std::string name = file.path.filename().string();
                    return IsTempName(name) ||
                        !ParseHashFromFilename(name, ".dxil");
                }),
            artifacts.end());
        auto manifests = CollectFiles(manifestsDirectory);
        manifests.erase(
            std::remove_if(
                manifests.begin(),
                manifests.end(),
                [](const FileInfo& file) {
                    const std::string name = file.path.filename().string();
                    return IsTempName(name) ||
                        !ParseHashFromFilename(name, ".manifest");
                }),
            manifests.end());

        const uint64_t artifactBytes = DirectorySummaryBytes(artifacts);
        const uint64_t manifestBytes = DirectorySummaryBytes(manifests);
        uint64_t totalBytes =
            artifactBytes > std::numeric_limits<uint64_t>::max() - manifestBytes
                ? std::numeric_limits<uint64_t>::max()
                : artifactBytes + manifestBytes;
        const uint64_t highWatermark =
            PercentOf(target.budgetBytes, kHighWatermarkPercent);
        const uint64_t lowWatermark =
            PercentOf(target.budgetBytes, kLowWatermarkPercent);
        if (totalBytes <= highWatermark) {
            return totalBytes;
        }

        std::sort(
            artifacts.begin(),
            artifacts.end(),
            [](const FileInfo& left, const FileInfo& right) {
                return left.writeTime < right.writeTime;
            });
        std::set<std::filesystem::path> deleted;
        for (const FileInfo& artifact : artifacts) {
            if (totalBytes <= lowWatermark) {
                break;
            }
            if (!SafeDeletePath(artifact.path)) {
                continue;
            }
            deleted.insert(artifact.path);
            totalBytes = totalBytes >= artifact.size
                ? totalBytes - artifact.size
                : 0;

            const auto hash = ParseHashFromFilename(
                artifact.path.filename().string(), ".dxil");
            if (!hash) {
                continue;
            }
            const auto matching = manifestsByCompile.find(hash->ToHex());
            if (matching == manifestsByCompile.end()) {
                continue;
            }
            for (const FileInfo& manifest : matching->second) {
                if (deleted.contains(manifest.path) ||
                    !SafeDeletePath(manifest.path)) {
                    continue;
                }
                deleted.insert(manifest.path);
                totalBytes = totalBytes >= manifest.size
                    ? totalBytes - manifest.size
                    : 0;
            }
        }

        if (totalBytes > lowWatermark) {
            std::sort(
                manifests.begin(),
                manifests.end(),
                [](const FileInfo& left, const FileInfo& right) {
                    return left.writeTime < right.writeTime;
                });
            for (const FileInfo& manifest : manifests) {
                if (totalBytes <= lowWatermark) {
                    break;
                }
                if (deleted.contains(manifest.path) ||
                    !SafeDeletePath(manifest.path)) {
                    continue;
                }
                deleted.insert(manifest.path);
                totalBytes = totalBytes >= manifest.size
                    ? totalBytes - manifest.size
                    : 0;
            }
        }
        return totalBytes;
    }
}
