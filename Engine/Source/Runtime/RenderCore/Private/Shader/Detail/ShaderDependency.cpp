#include "Shader/Detail/ShaderDependency.h"

#include "ContentPaths.h"

#include <fstream>
#include <limits>
#include <system_error>

namespace DSM::ShaderCacheDetail {
    std::expected<const ShaderSourceFile*, std::string>
    ShaderSourceSet::AddFile(ShaderSourceFile file)
    {
        auto iterator = m_Files.find(file.virtualPath);
        if (iterator != m_Files.end()) {
            const ShaderSourceFile& existing = iterator->second;
            if (existing.bytes.size() != file.bytes.size() ||
                existing.contentHash != file.contentHash ||
                existing.bytes != file.bytes) {
                return std::unexpected(
                    "同一次编译中 Shader 依赖内容发生变化: " + file.virtualPath);
            }
            return &existing;
        }

        auto [inserted, insertedSuccessfully] =
            m_Files.emplace(file.virtualPath, std::move(file));
        if (!insertedSuccessfully) {
            return std::unexpected("登记 Shader 依赖失败: " + inserted->first);
        }
        return &inserted->second;
    }

    const ShaderSourceFile* ShaderSourceSet::Find(std::string_view virtualPath) const noexcept
    {
        const auto iterator = m_Files.find(virtualPath);
        return iterator == m_Files.end() ? nullptr : &iterator->second;
    }

    ShaderDependencyList ShaderSourceSet::BuildDependencyList() const
    {
        ShaderDependencyList result{};
        result.reserve(m_Files.size());
        for (const auto& [virtualPath, file] : m_Files) {
            result.push_back(ShaderDependencyEntry{
                .virtualPath = virtualPath,
                .byteSize = static_cast<uint64_t>(file.bytes.size()),
                .contentHash = file.contentHash
            });
        }
        return result;
    }

    StableHash128 ComputeSourceContentHash(std::span<const uint8_t> bytes)
    {
        StableHasher128 hasher{};
        hasher.WriteUInt64(bytes.size());
        hasher.WriteBytes(bytes.data(), bytes.size());
        return hasher.Finish();
    }

    std::expected<ShaderSourceFile, std::string>
    LoadShaderSourceFile(std::string_view canonicalVirtualPath)
    {
        const auto resolvedPath = ContentPaths::ResolveVirtualForRead(canonicalVirtualPath);
        if (!resolvedPath) {
            return std::unexpected(
                "Shader 源文件无法解析: " + std::string{canonicalVirtualPath} +
                " (" + resolvedPath.error().message + ")");
        }

        std::error_code error;
        if (!std::filesystem::is_regular_file(*resolvedPath, error) || error) {
            return std::unexpected(
                "Shader 源文件不存在: " + std::string{canonicalVirtualPath});
        }

        std::ifstream input{ *resolvedPath, std::ios::binary | std::ios::ate };
        if (!input) {
            return std::unexpected(
                "无法打开 Shader 源文件: " + resolvedPath->string());
        }
        const std::streamoff fileSize = input.tellg();
        if (fileSize < 0 ||
            static_cast<uint64_t>(fileSize) >
                static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
            return std::unexpected(
                "Shader 源文件长度无效: " + resolvedPath->string());
        }

        std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
        input.seekg(0, std::ios::beg);
        if (!bytes.empty()) {
            input.read(
                reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
        }
        if (!input) {
            return std::unexpected(
                "读取 Shader 源文件失败: " + resolvedPath->string());
        }

        ShaderSourceFile file{
            .virtualPath = std::string{canonicalVirtualPath},
            .physicalPath = *resolvedPath,
            .bytes = std::move(bytes),
            .contentHash = {}
        };
        file.contentHash = ComputeSourceContentHash(file.bytes);
        return file;
    }
}
