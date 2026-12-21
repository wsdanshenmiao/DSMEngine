#include "DSM/PluginApi/DSMPluginManager.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using DSM::DSMPluginManager;

    struct UiState
    {
        int texts = 0;
        int buttons = 0;
    };

    void UiText(void* context, const char*)
    {
        ++static_cast<UiState*>(context)->texts;
    }

    int32_t UiButton(void*, const char*)
    {
        return 0;
    }

    int32_t UiCheckbox(void*, const char*, int32_t*)
    {
        return 0;
    }

    bool Check(bool condition, const std::string& message)
    {
        if (!condition)
        {
            std::cerr << "[FAIL] " << message << '\n';
        }
        return condition;
    }

    std::filesystem::path RepositoryRoot()
    {
        std::filesystem::path current = std::filesystem::current_path();
        while (!current.empty())
        {
            if (std::filesystem::is_directory(current / "Engine") &&
                std::filesystem::is_directory(current / "Projects"))
            {
                return current;
            }
            const auto parent = current.parent_path();
            if (parent == current)
            {
                break;
            }
            current = parent;
        }
        return std::filesystem::current_path();
    }

    bool ReadJson(const std::filesystem::path& path, nlohmann::json& value)
    {
        std::ifstream stream{path};
        if (!stream)
        {
            return false;
        }
        stream >> value;
        return true;
    }

    bool WriteJson(const std::filesystem::path& path, const nlohmann::json& value)
    {
        std::ofstream stream{path, std::ios::trunc};
        if (!stream)
        {
            return false;
        }
        stream << value.dump(2) << '\n';
        return stream.good();
    }

    std::filesystem::path FreshCase(const std::filesystem::path& root, const std::string& name)
    {
        const auto directory = root / "build/verification/plugin-contract/cases" / name;
        std::error_code error{};
        std::filesystem::remove_all(directory, error);
        std::filesystem::create_directories(directory, error);
        return directory;
    }

    bool CopyFile(const std::filesystem::path& source, const std::filesystem::path& destination)
    {
        std::error_code error{};
        std::filesystem::copy_file(
            source,
            destination,
            std::filesystem::copy_options::overwrite_existing,
            error);
        return !error;
    }

    struct SampleFiles
    {
        std::filesystem::path manifest;
        std::filesystem::path module;
    };

    bool FindSamplePlugin(const std::filesystem::path& root, SampleFiles& files)
    {
        std::error_code error{};
        for (std::filesystem::recursive_directory_iterator it(
                 root / "Engine/Binaries",
                 std::filesystem::directory_options::skip_permission_denied,
                 error),
             end;
             !error && it != end;
             it.increment(error))
        {
            if (it->is_regular_file(error) &&
                it->path().filename() == "DSMSamplePlugin.dsmplugin.json")
            {
                files.manifest = it->path();
                files.module = it->path().parent_path() / "DSMSamplePlugin.dll";
                return std::filesystem::is_regular_file(files.module);
            }
        }
        return false;
    }

    bool LoadRoot(DSMPluginManager& manager, const std::filesystem::path& root, uint32_t hostMask)
    {
        const std::wstring wideRoot = root.wstring();
        const wchar_t* roots[] = {wideRoot.c_str()};
        return manager.LoadRoots(roots, 1, hostMask);
    }

    bool ExpectLoadFailure(const std::filesystem::path& root, uint32_t hostMask, const char* fragment)
    {
        DSMPluginManager manager{};
        if (LoadRoot(manager, root, hostMask))
        {
            return Check(false, std::string{"预期加载失败但成功了: "} + root.string());
        }
        const std::string message = manager.LastError();
        return Check(
            message.find(fragment) != std::string::npos,
            "错误诊断缺少期望文本: " + std::string{fragment} + "，实际: " + message);
    }
}

int main()
{
    const std::filesystem::path root = RepositoryRoot();
    SampleFiles sample{};
    if (!Check(FindSamplePlugin(root, sample), "找不到已构建的 SamplePlugin"))
    {
        return 1;
    }

    bool passed = true;

    {
        const auto directory = FreshCase(root, "valid-sample");
        passed &= Check(
            CopyFile(sample.manifest, directory / "DSMSamplePlugin.dsmplugin.json"),
            "复制 SamplePlugin manifest 失败");
        passed &= Check(
            CopyFile(sample.module, directory / "DSMSamplePlugin.dll"),
            "复制 SamplePlugin DLL 失败");

        DSMPluginManager manager{};
        passed &= Check(
            LoadRoot(manager, directory, DSM_PLUGIN_HOST_EDITOR),
            std::string{"SamplePlugin 应加载成功: "} + manager.LastError());
        passed &= Check(manager.GetPluginCount() == 1, "SamplePlugin 插件数量错误");
        passed &= Check(manager.GetPanelCount() == 1, "SamplePlugin 面板注册数量错误");
        passed &= Check(manager.GetCommandCount() == 1, "SamplePlugin 命令注册数量错误");

        char provider[128]{};
        passed &= Check(
            manager.HasCapability("dsm.sample.panel", provider, sizeof(provider)) &&
                std::string{provider} == "dsm.sample-plugin",
            "SamplePlugin 能力查询错误");
        UiState uiState{};
        DSMEditorUiContextV1 ui{};
        ui.structSize = sizeof(ui);
        ui.hostContext = &uiState;
        ui.text = &UiText;
        ui.button = &UiButton;
        ui.checkbox = &UiCheckbox;
        passed &= Check(manager.InvokePanel(0, &ui), "SamplePlugin 面板回调失败");
        passed &= Check(uiState.texts > 0, "SamplePlugin 面板没有调用宿主文本 API");
        passed &= Check(manager.InvokeCommand(0), "SamplePlugin 命令回调失败");
        passed &= Check(manager.Unload(), std::string{"SamplePlugin 卸载失败: "} + manager.LastError());
    }

    {
        const auto directory = FreshCase(root, "invalid-host-phase");
        const auto manifestPath = directory / "DSMSamplePlugin.dsmplugin.json";
        passed &= Check(CopyFile(sample.manifest, manifestPath), "复制 manifest 失败");
        passed &= Check(CopyFile(sample.module, directory / "DSMSamplePlugin.dll"), "复制 DLL 失败");
        nlohmann::json manifest{};
        passed &= Check(ReadJson(manifestPath, manifest), "读取 manifest 失败");
        manifest["hosts"] = {"runtime"};
        manifest["loadPhase"] = "editor";
        passed &= Check(WriteJson(manifestPath, manifest), "写入 manifest 失败");
        passed &= ExpectLoadFailure(directory, DSM_PLUGIN_HOST_RUNTIME, "阶段");
    }

    {
        const auto directory = FreshCase(root, "bad-digest");
        const auto manifestPath = directory / "DSMSamplePlugin.dsmplugin.json";
        passed &= Check(CopyFile(sample.manifest, manifestPath), "复制 manifest 失败");
        passed &= Check(CopyFile(sample.module, directory / "DSMSamplePlugin.dll"), "复制 DLL 失败");
        nlohmann::json manifest{};
        passed &= Check(ReadJson(manifestPath, manifest), "读取 manifest 失败");
        std::string digest = manifest["sha256"].get<std::string>();
        digest[0] = digest[0] == '0' ? '1' : '0';
        manifest["sha256"] = digest;
        passed &= Check(WriteJson(manifestPath, manifest), "写入 manifest 失败");
        passed &= ExpectLoadFailure(directory, DSM_PLUGIN_HOST_EDITOR, "SHA-256");
    }

    {
        const auto directory = FreshCase(root, "missing-dependency");
        const auto manifestPath = directory / "DSMSamplePlugin.dsmplugin.json";
        passed &= Check(CopyFile(sample.manifest, manifestPath), "复制 manifest 失败");
        passed &= Check(CopyFile(sample.module, directory / "DSMSamplePlugin.dll"), "复制 DLL 失败");
        nlohmann::json manifest{};
        passed &= Check(ReadJson(manifestPath, manifest), "读取 manifest 失败");
        manifest["requires"] = {"missing.plugin"};
        passed &= Check(WriteJson(manifestPath, manifest), "写入 manifest 失败");
        passed &= ExpectLoadFailure(directory, DSM_PLUGIN_HOST_EDITOR, "缺少依赖");
    }

    {
        const auto directory = FreshCase(root, "dependency-cycle");
        passed &= Check(CopyFile(sample.module, directory / "DSMSamplePlugin.dll"), "复制 DLL 失败");
        nlohmann::json base{};
        passed &= Check(ReadJson(sample.manifest, base), "读取 manifest 失败");
        for (const char* id : {"dsm.cycle.a", "dsm.cycle.b"})
        {
            nlohmann::json manifest = base;
            manifest["id"] = id;
            manifest["requires"] = {std::string{id} == "dsm.cycle.a" ? "dsm.cycle.b" : "dsm.cycle.a"};
            manifest["capabilities"] = nlohmann::json::array();
            manifest["provides"] = nlohmann::json::array();
            passed &= Check(
                WriteJson(directory / (std::string{id} + ".dsmplugin.json"), manifest),
                "写入循环依赖 manifest 失败");
        }
        passed &= ExpectLoadFailure(directory, DSM_PLUGIN_HOST_EDITOR, "循环");
    }

    {
        const auto directory = FreshCase(root, "duplicate-id");
        passed &= Check(CopyFile(sample.module, directory / "DSMSamplePlugin.dll"), "复制 DLL 失败");
        nlohmann::json manifest{};
        passed &= Check(ReadJson(sample.manifest, manifest), "读取 manifest 失败");
        passed &= Check(WriteJson(directory / "one.dsmplugin.json", manifest), "写入 manifest 失败");
        passed &= Check(WriteJson(directory / "two.dsmplugin.json", manifest), "写入 manifest 失败");
        passed &= ExpectLoadFailure(directory, DSM_PLUGIN_HOST_EDITOR, "重复");
    }

    const auto fixtures = root / "build/verification/plugin-contract/fixtures";
    {
        DSMPluginManager manager{};
        passed &= Check(
            !LoadRoot(manager, fixtures / "DSMContractRegisterFail", DSM_PLUGIN_HOST_EDITOR) &&
                std::string{manager.LastError()}.find("Register") != std::string::npos,
            "Register 失败事务未正确诊断");
    }
    {
        DSMPluginManager manager{};
        passed &= Check(
            !LoadRoot(manager, fixtures / "DSMContractStartupFail", DSM_PLUGIN_HOST_EDITOR) &&
                std::string{manager.LastError()}.find("Startup") != std::string::npos,
            "Startup 失败事务未正确诊断");
    }
    {
        DSMPluginManager manager{};
        passed &= Check(
            LoadRoot(manager, fixtures / "DSMContractLeakToken", DSM_PLUGIN_HOST_EDITOR),
            std::string{"未归还令牌 fixture 应成功启动: "} + manager.LastError());
        passed &= Check(
            !manager.Unload() &&
                std::string{manager.LastError()}.find("未归还") != std::string::npos,
            "未归还令牌时宿主未拒绝卸载");
    }

    if (!passed)
    {
        return 1;
    }
    std::cout << "PluginContractTests 通过\n";
    return 0;
}
