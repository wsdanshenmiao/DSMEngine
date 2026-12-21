#include "Runtime/RenderCore/Shader/Detail/ShaderDiskCache.h"

#include "Runtime/Core/Macro.h"
#include "Runtime/EngineRuntime/DSMEngine.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <format>
#include <fstream>
#include <process.h>
#include <system_error>

namespace DSM::ShaderCacheDetail {
    namespace {
        constexpr std::array<uint8_t, 8> kMagic{
            'D', 'S', 'M', 'D', 'X', 'I', 'L', '1'
        };
        constexpr uint32_t kDiskFormatVersion = 1;
        constexpr uint64_t kMaxPayloadSize = 1024ull * 1024ull * 1024ull;
        // 进程内原子计数配合 PID，生成跨进程不冲突的临时文件名。
        std::atomic<uint64_t> s_TempFileCounter{ 0 };

        // 文件头固定为紧凑布局，读取时必须先通过 magic、版本、key、长度和 checksum 校验。
#pragma pack(push, 1)
        struct DiskCacheHeader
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
#pragma pack(pop)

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

        bool MatchesKey(
            const DiskCacheHeader& header,
            const ShaderCompileKey& key)
        {
            // 文件名本身也来自 key hash；这里再次校验，防止错误命名或文件被替换后误命中。
            const auto keyHash = ComputeShaderCompileKeyHash(key);
            return header.magic == kMagic &&
                header.formatVersion == kDiskFormatVersion &&
                header.reserved == 0 &&
                header.keyLow == keyHash.low &&
                header.keyHigh == keyHash.high;
        }

        void WarnInvalidCache(
            const std::filesystem::path& path,
            std::string_view reason)
        {
            if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                DSM_CORE_WARN("{} Shader 缓存: {}", reason, path.string());
            }
            else {
                std::fprintf(stderr, "%.*s Shader 缓存: %s\n",
                    static_cast<int>(reason.size()), reason.data(), path.string().c_str());
            }
        }

        void RemoveInvalidCache(const std::filesystem::path& path)
        {
            std::error_code error;
            std::filesystem::remove(path, error);
            if (error) {
                WarnInvalidCache(path, std::format(
                    "无法删除无效 Shader 缓存 ({})", error.message()));
            }
        }
    }

    ShaderDiskCache::ShaderDiskCache(ShaderDiskCacheConfig config)
        : m_Config(std::move(config)) {}

    void ShaderDiskCache::SetConfig(ShaderDiskCacheConfig config)
    {
        m_Config = std::move(config);
    }

    std::filesystem::path ShaderDiskCache::ResolvePath(const ShaderCompileKey& key) const
    {
        const auto origin = GetShaderOrigin(key.desc.fileName);
        if (!origin) {
            return {};
        }

        // 引擎缓存跨项目共享；项目缓存必须留在各自 Intermediate，避免不同工作树互相覆盖。
        std::filesystem::path directory{};
        if (*origin == ContentPaths::ShaderOrigin::Engine) {
            directory = m_Config.engineCacheRoot;
        }
        else {
            if (m_Config.projectIntermediateRoot.empty()) {
                return {};
            }
            directory = m_Config.projectIntermediateRoot / "ShaderCache";
        }

        const auto hash = ComputeShaderCompileKeyHash(key);
        return directory / (hash.ToHex() + ".dxil");
    }

    std::expected<std::optional<ShaderByteCode>, ShaderDiskCacheError>
    ShaderDiskCache::Load(const ShaderCompileKey& key) const
    {
        const auto path = ResolvePath(key);
        if (path.empty()) {
            return std::optional<ShaderByteCode>{};
        }

        std::error_code fileError;
        if (!std::filesystem::exists(path, fileError)) {
            if (fileError) {
                return std::unexpected(MakeError(path, "检查 Shader 缓存失败"));
            }
            return std::optional<ShaderByteCode>{};
        }

        std::ifstream input{ path, std::ios::binary };
        if (!input) {
            return std::unexpected(MakeError(path, "打开 Shader 缓存失败"));
        }

        // 头无效、payload 超限或文件截断都视为缓存损坏，删除后回退到重新编译。
        DiskCacheHeader header{};
        input.read(reinterpret_cast<char*>(&header), sizeof(header));
        if (!input || !MatchesKey(header, key) ||
            header.payloadSize == 0 || header.payloadSize > kMaxPayloadSize) {
            input.close();
            RemoveInvalidCache(path);
            WarnInvalidCache(path, "删除无效");
            return std::optional<ShaderByteCode>{};
        }

        std::vector<uint8_t> bytes(static_cast<size_t>(header.payloadSize));
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!input) {
            input.close();
            RemoveInvalidCache(path);
            WarnInvalidCache(path, "删除截断");
            return std::optional<ShaderByteCode>{};
        }

        char trailing = 0;
        input.read(&trailing, 1);
        if (input.gcount() != 0) {
            input.close();
            RemoveInvalidCache(path);
            WarnInvalidCache(path, "删除带尾随数据的");
            return std::optional<ShaderByteCode>{};
        }
        if (!input.eof()) {
            return std::unexpected(MakeError(path, "检查 Shader 缓存尾部失败"));
        }

        const auto checksum = ComputeChecksum(bytes);
        // checksum 覆盖完整 payload，确保返回的 DXIL 不是半写入或被外部篡改的内容。
        if (checksum.low != header.checksumLow || checksum.high != header.checksumHigh) {
            input.close();
            RemoveInvalidCache(path);
            WarnInvalidCache(path, "删除 checksum 不匹配的");
            return std::optional<ShaderByteCode>{};
        }

        return std::optional<ShaderByteCode>{
            std::in_place,
            key.desc,
            std::move(bytes)
        };
    }

    std::expected<void, ShaderDiskCacheError>
    ShaderDiskCache::Store(
        const ShaderCompileKey& key,
        std::span<const uint8_t> byteCode)
    {
        const auto path = ResolvePath(key);
        if (path.empty()) {
            return std::unexpected(MakeError(path, "Shader 缓存目录不可用"));
        }
        if (byteCode.empty()) {
            return std::unexpected(MakeError(path, "拒绝写入空 Shader 字节码"));
        }
        if (byteCode.size() > kMaxPayloadSize) {
            return std::unexpected(MakeError(path, "Shader 字节码超过磁盘缓存上限"));
        }

        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return std::unexpected(MakeError(path, "创建 Shader 缓存目录失败"));
        }
        const bool targetExists = std::filesystem::exists(path, error);
        if (error) {
            return std::unexpected(MakeError(path, "检查 Shader 缓存文件失败"));
        }
        if (targetExists) {
            return {};
        }

        // 文件头记录完整编译 key 的 hash 和 payload 校验值，读取方无需解析 DXIL 即可验证。
        DiskCacheHeader header{};
        header.magic = kMagic;
        const auto keyHash = ComputeShaderCompileKeyHash(key);
        header.keyLow = keyHash.low;
        header.keyHigh = keyHash.high;
        header.payloadSize = byteCode.size();
        const auto checksum = ComputeChecksum(byteCode);
        header.checksumLow = checksum.low;
        header.checksumHigh = checksum.high;

        const auto tempPath = path.parent_path() /
            (path.filename().string() + ".tmp-" +
                std::to_string(static_cast<unsigned long>(_getpid())) + "-" +
                std::to_string(s_TempFileCounter.fetch_add(1, std::memory_order_relaxed)));
        // 正式文件只在临时文件完整写出并关闭后出现，崩溃最多留下可清理的 .tmp 文件。
        std::ofstream output{ tempPath, std::ios::binary | std::ios::trunc };
        if (!output) {
            return std::unexpected(MakeError(tempPath, "创建 Shader 缓存临时文件失败"));
        }
        output.write(reinterpret_cast<const char*>(&header), sizeof(header));
        output.write(
            reinterpret_cast<const char*>(byteCode.data()),
            static_cast<std::streamsize>(byteCode.size()));
        output.flush();
        if (!output) {
            output.close();
            std::filesystem::remove(tempPath, error);
            return std::unexpected(MakeError(tempPath, "写入 Shader 缓存临时文件失败"));
        }
        output.close();
        if (!output) {
            std::filesystem::remove(tempPath, error);
            return std::unexpected(MakeError(tempPath, "关闭 Shader 缓存临时文件失败"));
        }

        std::filesystem::rename(tempPath, path, error);
        if (error) {
            // 其他进程可能先发布了同一 key；目标已存在时视为成功，并丢弃自己的临时文件。
            std::error_code existsError;
            const bool competingTargetExists =
                std::filesystem::exists(path, existsError);
            std::error_code removeError;
            std::filesystem::remove(tempPath, removeError);
            if (competingTargetExists && !existsError) {
                return {};
            }
            return std::unexpected(MakeError(path, "原子发布 Shader 缓存失败"));
        }
        return {};
    }
}
