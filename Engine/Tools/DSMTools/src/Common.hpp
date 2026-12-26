#pragma once

#include "Tool.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace dsm::tools
{
    std::filesystem::path path_from_utf8(std::string_view value);
    std::string path_to_utf8(const std::filesystem::path& value);
    std::string path_to_generic_utf8(const std::filesystem::path& value);
    std::filesystem::path normalized_absolute(const std::filesystem::path& value);
    bool path_is_within(
        const std::filesystem::path& base,
        const std::filesystem::path& candidate,
        bool allowEqual = false);
    bool path_equal(
        const std::filesystem::path& left,
        const std::filesystem::path& right);

    std::string read_text_file(const std::filesystem::path& path, std::string_view label);
    void write_text_file(
        const std::filesystem::path& path,
        std::string_view content);
    Json read_json_file(const std::filesystem::path& path, std::string_view label);
    void write_json_file(const std::filesystem::path& path, const Json& document);
    void ensure_directory(const std::filesystem::path& path);
    void copy_file(
        const std::filesystem::path& source,
        const std::filesystem::path& destination,
        std::string_view label,
        bool skipIdentical = false);
    void remove_all_within(
        const std::filesystem::path& allowedRoot,
        const std::filesystem::path& target,
        bool allowRoot = false);
    void remove_sidecars(
        const std::filesystem::path& directory,
        std::string_view baseName);

    bool is_safe_file_name(std::string_view value);
    std::filesystem::path resolve_safe_relative_path(
        const std::filesystem::path& root,
        std::string_view relative,
        std::string_view label);
    std::string trim_ascii(std::string_view value);
    std::string to_lower_ascii(std::string value);
    bool parse_on_off(std::string_view value, std::string_view optionName);
    std::vector<std::string> split_semicolon(std::string_view value);

    std::string sha256_bytes(std::string_view bytes);
    std::string sha256_file(const std::filesystem::path& path);
}
