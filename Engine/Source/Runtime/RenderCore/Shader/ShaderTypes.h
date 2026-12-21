#pragma once
#ifndef __RENDER_SHADER_TYPES_H__
#define __RENDER_SHADER_TYPES_H__

#include "Runtime/Graphics/Shader.h"
#include "Runtime/Core/Utils/Utils.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace DSM {
    class ShaderDefines
    {
    public:
        ShaderDefines() = default;
        ShaderDefines(std::initializer_list<std::pair<std::string, std::string>> initList)
        {
            for (const auto& pair : initList) {
                AddDefine(pair.first, pair.second);
            }
        }
        ShaderDefines(const std::vector<std::pair<std::string, std::string>>& defines)
        {
            for (const auto& pair : defines) {
                AddDefine(pair.first, pair.second);
            }
        }

        ShaderDefines(const ShaderDefines& other) = default;
        ShaderDefines& operator=(const ShaderDefines& other) = default;
        ShaderDefines(ShaderDefines&&) = default;
        ShaderDefines& operator=(ShaderDefines&&) = default;

        void AddDefine(const std::string& name, const std::string& value)
        {
            m_Defines[Utility::UTF8ToWString(name)] = Utility::UTF8ToWString(value);
        }

        void RemoveDefine(const std::string& name)
        {
            m_Defines.erase(Utility::UTF8ToWString(name));
        }

        const auto& GetDefines() const noexcept { return m_Defines; }

        bool operator==(const ShaderDefines& other) const = default;

    private:
        std::map<std::wstring, std::wstring> m_Defines{};
    };

    enum class ShaderMode
    {
        SM_6_0,
        SM_6_1,
        SM_6_2,
        SM_6_3,
        SM_6_4,
        SM_6_5,
        SM_6_6,
        SM_6_7,
        SM_6_8
    };

    enum class ShaderErrorCode
    {
        // 编译描述无效：缺少主文件或类型，或 stage/mode 不受支持。
        InvalidDesc,
        // 主 shader 文件无法解析、打开或读取。
        SourceNotFound,
        // include 目标不存在。预留错误码；当前 handler 失败会归入 CompileFailed。
        IncludeNotFound,
        // DXC 初始化、参数构建、编译状态或结果提取失败。
        CompileFailed,
        // 图形设备不可用。预留错误码；当前调用方在创建设备 Shader 前负责保证设备有效。
        DeviceUnavailable,
        // DXIL 已生成，但 IDevice::CreateShader 返回空 handle。
        CreateShaderFailed,
        // 磁盘缓存文件损坏。预留错误码；当前实现删除坏文件并回退为缓存 miss。
        CacheCorrupt,
        // 磁盘缓存打开、读取、写入或发布失败。预留错误码；当前实现警告后回退或禁用落盘。
        CacheIoFailed,
        // 项目 generation 在结果发布前变化；ShaderCache 会按新 generation 重试。
        StaleGeneration
    };

    struct ShaderCompileError
    {
        ShaderErrorCode code = ShaderErrorCode::CompileFailed;
        std::string virtualPath{};
        std::string entryPoint{};
        std::string diagnostic{};
    };

    struct ShaderCompilerOptions
    {
        bool debugInfo = false;
        bool optimize = true;
        bool warningsAsErrors = true;
        bool strictMode = true;

        bool operator==(const ShaderCompilerOptions& other) const = default;
    };

    // fileName 是 shader 的逻辑身份，进入缓存前必须规范化为 /EngineShaders/... 或 /GameShaders/...。
    struct ShaderCompileDesc
    {
        ShaderType type = ShaderType::None;
        ShaderMode mode = ShaderMode::SM_6_6;
        std::string fileName{};
        std::string enterPoint{};
        ShaderDefines defines{};

        ShaderCompileDesc& SetType(ShaderType value) { type = value; return *this; }
        ShaderCompileDesc& SetMode(ShaderMode value) { mode = value; return *this; }
        ShaderCompileDesc& SetFilename(const std::string& name) { fileName = name; return *this; }
        ShaderCompileDesc& SetEnterPoint(const std::string& value) { enterPoint = value; return *this; }
        ShaderCompileDesc& SetDefine(ShaderDefines value) { defines = std::move(value); return *this; }
        ShaderCompileDesc& AddDefine(const std::string& name, const std::string& value)
        {
            defines.AddDefine(name, value);
            return *this;
        }

        bool operator==(const ShaderCompileDesc& other) const = default;
    };

    // Shader 编译产物。编译和缓存策略由 ShaderCompiler/ShaderCache 负责，本类型只承载结果。
    class ShaderByteCode
    {
    public:
        ShaderByteCode(const ShaderCompileDesc& desc, std::vector<uint8_t> bytes)
            : m_Desc(desc), m_ByteCode(std::move(bytes)) {}

        const void* GetByteCode() const noexcept { return m_ByteCode.data(); }
        std::uint64_t GetByteCodeSize() const noexcept { return m_ByteCode.size(); }
        const ShaderCompileDesc& GetDesc() const noexcept { return m_Desc; }
        bool IsValid() const noexcept { return !m_ByteCode.empty(); }

        bool operator==(const ShaderByteCode& other) const = default;

    private:
        const ShaderCompileDesc m_Desc{};
        const std::vector<std::uint8_t> m_ByteCode{};
    };
}

template <>
struct std::hash<DSM::ShaderDefines>
{
    std::size_t operator()(const DSM::ShaderDefines& defines) const
    {
        std::size_t hash = 0;
        for (const auto& [name, value] : defines.GetDefines()) {
            hash = DSM::Utility::HashCombine(hash, name);
            hash = DSM::Utility::HashCombine(hash, value);
        }
        return hash;
    }
};

template <>
struct std::hash<DSM::ShaderCompileDesc>
{
    std::size_t operator()(const DSM::ShaderCompileDesc& desc) const
    {
        using namespace DSM::Utility;
        std::size_t hash = 0;
        hash = HashCombine(hash, static_cast<std::underlying_type_t<DSM::ShaderType>>(desc.type));
        hash = HashCombine(hash, static_cast<std::underlying_type_t<DSM::ShaderMode>>(desc.mode));
        hash = HashCombine(hash, desc.fileName);
        hash = HashCombine(hash, desc.enterPoint);
        hash = HashCombine(hash, desc.defines);
        return hash;
    }
};

#endif // !__RENDER_SHADER_TYPES_H__
