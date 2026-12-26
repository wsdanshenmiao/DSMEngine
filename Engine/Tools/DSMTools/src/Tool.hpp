#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace dsm::tools
{
    using Json = nlohmann::ordered_json;

    class ToolError : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    class UsageError : public ToolError
    {
    public:
        using ToolError::ToolError;
    };

    struct StageRuntimeOptions
    {
        std::string target;
        std::filesystem::path sourceDirectory;
        std::filesystem::path destination;
        std::string configDirectory;
        std::string manifest;
        bool streamline = true;
        std::filesystem::path dxcRuntimeDirectory;
        std::filesystem::path root;
    };

    struct StageSdkOptions
    {
        std::filesystem::path root;
        std::string configuration = "Debug";
        bool capture = false;
    };

    struct StagePluginOptions
    {
        std::string target;
        std::filesystem::path modulePath;
        std::filesystem::path sourceManifest;
        std::vector<std::filesystem::path> outputDirectories;
        std::string buildId = "development";
    };

    struct GenerateRuntimeManifestOptions
    {
        std::filesystem::path projectFile;
        std::filesystem::path modulePath;
        std::string moduleId;
        std::filesystem::path outputPath;
        std::string buildId = "development";
    };

    struct ValidateModuleGraphOptions
    {
        std::filesystem::path root;
        std::filesystem::path manifest;
        std::filesystem::path projectFile;
        std::filesystem::path runtimeManifest;
        std::string configurationDirectory;
        bool skipRuntimeManifest = false;
        bool jsonOutput = false;
    };

    struct ModuleGraphValidationResult
    {
        bool ok = false;
        std::string manifest;
        std::size_t moduleCount = 0;
        std::size_t projectCount = 0;
        std::size_t pluginCount = 0;
        std::vector<std::string> errors;
    };

    void stage_runtime_closure(const StageRuntimeOptions& options);
    void stage_sdk(const StageSdkOptions& options);
    void stage_plugin(const StagePluginOptions& options);
    void generate_runtime_manifest(const GenerateRuntimeManifestOptions& options);
    ModuleGraphValidationResult validate_module_graph(
        const ValidateModuleGraphOptions& options);
    void run_self_test(const std::filesystem::path& workRoot);

    int run_cli(const std::vector<std::string>& arguments);
}
