#include "Common.hpp"

#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace dsm::tools
{
    namespace
    {
        void print_usage(std::ostream& output)
        {
            output
                << "DSMTool - DSMEngine 构建期原生工具\n\n"
                << "用法:\n"
                << "  DSMTool stage-runtime --target <id> --source-directory <dir> "
                   "--destination <dir> --config-directory <name> --manifest <file> "
                   "[--streamline ON|OFF] [--dxc-runtime-directory <dir>] [--root <dir>]\n"
                << "  DSMTool stage-sdk --root <dir> [--configuration Debug|Release] "
                   "[--capture]\n"
                << "  DSMTool stage-plugin --target <name> --module-path <dll> "
                   "--source-manifest <json> --output-directory <dir> "
                   "[--output-directory <dir> ...] [--build-id <id>]\n"
                << "  DSMTool generate-runtime-manifest --project-file <file> "
                   "--module-path <dll> --output-path <json> [--module-id <id>] "
                   "[--build-id <id>]\n"
                << "  DSMTool validate-module-graph [--root <dir>] [--manifest <json>] "
                   "[--project-file <file>] [--runtime-manifest <json>] "
                   "[--configuration-directory <name>] [--skip-runtime-manifest] [--json]\n"
                << "  DSMTool self-test [--work-dir <dir>]\n";
        }

        std::string take_value(
            const std::vector<std::string>& arguments,
            std::size_t& index,
            std::string_view option)
        {
            if (index + 1 >= arguments.size())
            {
                throw UsageError(
                    "参数 " + std::string{option} + " 缺少值");
            }
            return arguments[++index];
        }

        bool is_help(std::string_view value)
        {
            return value == "--help" || value == "-h" || value == "help";
        }

        int run_stage_runtime(const std::vector<std::string>& arguments)
        {
            StageRuntimeOptions options;
            options.root = std::filesystem::current_path();
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--target")
                {
                    options.target = take_value(arguments, index, argument);
                }
                else if (argument == "--source-directory")
                {
                    options.sourceDirectory = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--destination")
                {
                    options.destination = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--config-directory")
                {
                    options.configDirectory =
                        take_value(arguments, index, argument);
                }
                else if (argument == "--manifest")
                {
                    options.manifest = take_value(arguments, index, argument);
                }
                else if (argument == "--streamline")
                {
                    options.streamline = parse_on_off(
                        take_value(arguments, index, argument),
                        argument);
                }
                else if (argument == "--no-streamline")
                {
                    options.streamline = false;
                }
                else if (argument == "--dxc-runtime-directory")
                {
                    options.dxcRuntimeDirectory = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--root")
                {
                    options.root = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else
                {
                    throw UsageError("stage-runtime 未知参数: " + argument);
                }
            }
            if (options.target.empty() || options.sourceDirectory.empty() ||
                options.destination.empty() ||
                options.configDirectory.empty() || options.manifest.empty())
            {
                throw UsageError(
                    "stage-runtime 需要 --target、--source-directory、"
                    "--destination、--config-directory 和 --manifest");
            }
            stage_runtime_closure(options);
            return 0;
        }

        int run_stage_sdk(const std::vector<std::string>& arguments)
        {
            StageSdkOptions options;
            options.root = std::filesystem::current_path();
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--root")
                {
                    options.root = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--configuration")
                {
                    options.configuration =
                        take_value(arguments, index, argument);
                }
                else if (argument == "--capture")
                {
                    options.capture = true;
                }
                else
                {
                    throw UsageError("stage-sdk 未知参数: " + argument);
                }
            }
            stage_sdk(options);
            return 0;
        }

        int run_stage_plugin(const std::vector<std::string>& arguments)
        {
            StagePluginOptions options;
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--target")
                {
                    options.target = take_value(arguments, index, argument);
                }
                else if (argument == "--module-path")
                {
                    options.modulePath = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--source-manifest")
                {
                    options.sourceManifest = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--output-directory")
                {
                    options.outputDirectories.push_back(path_from_utf8(
                        take_value(arguments, index, argument)));
                }
                else if (argument == "--output-directories")
                {
                    const auto values = split_semicolon(
                        take_value(arguments, index, argument));
                    for (const auto& value : values)
                    {
                        options.outputDirectories.push_back(
                            path_from_utf8(value));
                    }
                }
                else if (argument == "--build-id")
                {
                    options.buildId = take_value(arguments, index, argument);
                }
                else
                {
                    throw UsageError("stage-plugin 未知参数: " + argument);
                }
            }
            if (options.target.empty() || options.modulePath.empty() ||
                options.sourceManifest.empty() ||
                options.outputDirectories.empty())
            {
                throw UsageError(
                    "stage-plugin 需要 --target、--module-path、"
                    "--source-manifest 和 --output-directory");
            }
            stage_plugin(options);
            return 0;
        }

        int run_generate_runtime_manifest(
            const std::vector<std::string>& arguments)
        {
            GenerateRuntimeManifestOptions options;
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--project-file")
                {
                    options.projectFile = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--module-path")
                {
                    options.modulePath = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--module-id")
                {
                    options.moduleId = take_value(arguments, index, argument);
                }
                else if (argument == "--output-path")
                {
                    options.outputPath = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--build-id")
                {
                    options.buildId = take_value(arguments, index, argument);
                }
                else
                {
                    throw UsageError(
                        "generate-runtime-manifest 未知参数: " + argument);
                }
            }
            if (options.projectFile.empty() || options.modulePath.empty() ||
                options.outputPath.empty())
            {
                throw UsageError(
                    "generate-runtime-manifest 需要 --project-file、"
                    "--module-path 和 --output-path");
            }
            generate_runtime_manifest(options);
            return 0;
        }

        int run_validate_module_graph(
            const std::vector<std::string>& arguments)
        {
            ValidateModuleGraphOptions options;
            options.root = std::filesystem::current_path();
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--root")
                {
                    options.root = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--manifest")
                {
                    options.manifest = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--project-file")
                {
                    options.projectFile = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--runtime-manifest")
                {
                    options.runtimeManifest = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else if (argument == "--configuration-directory")
                {
                    options.configurationDirectory =
                        take_value(arguments, index, argument);
                }
                else if (argument == "--skip-runtime-manifest")
                {
                    options.skipRuntimeManifest = true;
                }
                else if (argument == "--json")
                {
                    options.jsonOutput = true;
                }
                else
                {
                    throw UsageError(
                        "validate-module-graph 未知参数: " + argument);
                }
            }
            const auto result = validate_module_graph(options);
            return result.ok ? 0 : 1;
        }

        int run_self_test_command(const std::vector<std::string>& arguments)
        {
            std::filesystem::path workRoot;
            for (std::size_t index = 2; index < arguments.size(); ++index)
            {
                const auto& argument = arguments[index];
                if (is_help(argument))
                {
                    print_usage(std::cout);
                    return 0;
                }
                if (argument == "--work-dir")
                {
                    workRoot = path_from_utf8(
                        take_value(arguments, index, argument));
                }
                else
                {
                    throw UsageError("self-test 未知参数: " + argument);
                }
            }
            run_self_test(workRoot);
            return 0;
        }
    }

    int run_cli(const std::vector<std::string>& arguments)
    {
        try
        {
            if (arguments.size() <= 1 || is_help(arguments[1]))
            {
                print_usage(arguments.size() <= 1 ? std::cerr : std::cout);
                return arguments.size() <= 1 ? 2 : 0;
            }
            const auto& command = arguments[1];
            if (command == "stage-runtime")
            {
                return run_stage_runtime(arguments);
            }
            if (command == "stage-sdk")
            {
                return run_stage_sdk(arguments);
            }
            if (command == "stage-plugin")
            {
                return run_stage_plugin(arguments);
            }
            if (command == "generate-runtime-manifest")
            {
                return run_generate_runtime_manifest(arguments);
            }
            if (command == "validate-module-graph")
            {
                return run_validate_module_graph(arguments);
            }
            if (command == "self-test")
            {
                return run_self_test_command(arguments);
            }
            throw UsageError("未知子命令: " + command);
        }
        catch (const UsageError& error)
        {
            std::cerr << "error: " << error.what() << "\n";
            print_usage(std::cerr);
            return 2;
        }
        catch (const std::exception& error)
        {
            std::cerr << "error: " << error.what() << "\n";
            return 1;
        }
    }
}

#ifdef _WIN32
namespace
{
    std::string wide_to_utf8(const wchar_t* value)
    {
        if (value == nullptr)
        {
            return {};
        }
        const int length = ::WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            value,
            -1,
            nullptr,
            0,
            nullptr,
            nullptr);
        if (length <= 0)
        {
            throw dsm::tools::ToolError("命令行参数不是有效的 Unicode 文本");
        }
        std::string output(static_cast<std::size_t>(length), '\0');
        if (::WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                value,
                -1,
                output.data(),
                length,
                nullptr,
                nullptr) <= 0)
        {
            throw dsm::tools::ToolError("无法转换命令行参数到 UTF-8");
        }
        output.pop_back();
        return output;
    }
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        std::vector<std::string> arguments;
        arguments.reserve(static_cast<std::size_t>(argc));
        for (int index = 0; index < argc; ++index)
        {
            arguments.push_back(wide_to_utf8(argv[index]));
        }
        return dsm::tools::run_cli(arguments);
    }
    catch (const std::exception& error)
    {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
#else
int main(int argc, char** argv)
{
    std::vector<std::string> arguments;
    arguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index)
    {
        arguments.emplace_back(argv[index]);
    }
    return dsm::tools::run_cli(arguments);
}
#endif
