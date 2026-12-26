#include "Common.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <system_error>
#include <thread>

namespace dsm::tools
{
    namespace
    {
        const Json& require_object(const Json& value, std::string_view label)
        {
            if (!value.is_object())
            {
                throw ToolError(std::string{label} + " 必须是 JSON object");
            }
            return value;
        }

        std::string path_component_key(std::string value)
        {
#ifdef _WIN32
            return to_lower_ascii(std::move(value));
#else
            return value;
#endif
        }

        std::string bytes_to_hex(const std::array<std::uint8_t, 32>& bytes)
        {
            constexpr char digits[] = "0123456789abcdef";
            std::string result;
            result.resize(bytes.size() * 2);
            for (std::size_t index = 0; index < bytes.size(); ++index)
            {
                result[index * 2] = digits[(bytes[index] >> 4U) & 0x0fU];
                result[index * 2 + 1] = digits[bytes[index] & 0x0fU];
            }
            return result;
        }

        constexpr std::array<std::uint32_t, 64> kSha256RoundConstants{
            0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
            0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
            0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
            0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
            0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
            0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
            0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
            0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
            0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
            0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
            0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
            0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
            0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
            0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
            0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
            0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

        std::uint32_t rotate_right(std::uint32_t value, std::uint32_t count)
        {
            return (value >> count) | (value << (32U - count));
        }
    }

    std::filesystem::path path_from_utf8(std::string_view value)
    {
        const auto* begin = reinterpret_cast<const char8_t*>(value.data());
        return std::filesystem::path(std::u8string(begin, begin + value.size()));
    }

    std::string path_to_utf8(const std::filesystem::path& value)
    {
        const std::u8string text = value.u8string();
        return std::string(
            reinterpret_cast<const char*>(text.data()),
            text.size());
    }

    std::string path_to_generic_utf8(const std::filesystem::path& value)
    {
        const std::u8string text = value.generic_u8string();
        return std::string(
            reinterpret_cast<const char*>(text.data()),
            text.size());
    }

    std::filesystem::path normalized_absolute(const std::filesystem::path& value)
    {
        std::error_code error;
        auto absolute = std::filesystem::absolute(value, error);
        if (error)
        {
            throw ToolError(
                "无法解析绝对路径: " + path_to_utf8(value) + ": " + error.message());
        }
        auto normalized = std::filesystem::weakly_canonical(absolute, error);
        if (error)
        {
            normalized = absolute.lexically_normal();
        }
        return normalized;
    }

    bool path_is_within(
        const std::filesystem::path& base,
        const std::filesystem::path& candidate,
        bool allowEqual)
    {
        const auto basePath = normalized_absolute(base);
        const auto candidatePath = normalized_absolute(candidate);
        auto baseIt = basePath.begin();
        auto candidateIt = candidatePath.begin();
        for (; baseIt != basePath.end(); ++baseIt, ++candidateIt)
        {
            if (candidateIt == candidatePath.end() ||
                path_component_key(path_to_utf8(*baseIt)) !=
                    path_component_key(path_to_utf8(*candidateIt)))
            {
                return false;
            }
        }
        if (allowEqual)
        {
            return true;
        }
        return candidateIt != candidatePath.end();
    }

    bool path_equal(
        const std::filesystem::path& left,
        const std::filesystem::path& right)
    {
        return path_component_key(path_to_utf8(normalized_absolute(left))) ==
            path_component_key(path_to_utf8(normalized_absolute(right)));
    }

    std::string read_text_file(
        const std::filesystem::path& path,
        std::string_view label)
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            throw ToolError(
                std::string{label} + " 无法读取: " + path_to_utf8(path));
        }
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        if (!stream.good() && !stream.eof())
        {
            throw ToolError(
                std::string{label} + " 读取失败: " + path_to_utf8(path));
        }
        return buffer.str();
    }

    void write_text_file(
        const std::filesystem::path& path,
        std::string_view content)
    {
        if (path.has_parent_path())
        {
            ensure_directory(path.parent_path());
        }
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream)
        {
            throw ToolError("无法写入文件: " + path_to_utf8(path));
        }
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.flush();
        if (!stream)
        {
            throw ToolError("写入文件失败: " + path_to_utf8(path));
        }
    }

    Json read_json_file(
        const std::filesystem::path& path,
        std::string_view label)
    {
        const std::string text = read_text_file(path, label);
        try
        {
            Json value = Json::parse(text);
            require_object(value, label);
            return value;
        }
        catch (const nlohmann::json::exception& error)
        {
            throw ToolError(
                std::string{label} + " JSON 无效: " + path_to_utf8(path) +
                ": " + error.what());
        }
    }

    void write_json_file(
        const std::filesystem::path& path,
        const Json& document)
    {
        write_text_file(path, document.dump(2) + "\n");
    }

    void ensure_directory(const std::filesystem::path& path)
    {
        if (path.empty())
        {
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(path, error);
        if (error)
        {
            throw ToolError(
                "无法创建目录: " + path_to_utf8(path) + ": " + error.message());
        }
    }

    void copy_file(
        const std::filesystem::path& source,
        const std::filesystem::path& destination,
        std::string_view label,
        bool skipIdentical)
    {
        std::error_code error;
        if (!std::filesystem::is_regular_file(source, error) || error)
        {
            throw ToolError(
                std::string{label} + " 文件不存在: " + path_to_utf8(source));
        }
        if (path_equal(source, destination))
        {
            return;
        }
        if (destination.has_parent_path())
        {
            ensure_directory(destination.parent_path());
        }
        if (skipIdentical && std::filesystem::is_regular_file(destination, error) && !error)
        {
            const auto sourceSize = std::filesystem::file_size(source, error);
            const auto destinationSize = error
                ? std::numeric_limits<std::uintmax_t>::max()
                : std::filesystem::file_size(destination, error);
            const auto sourceTime = std::filesystem::last_write_time(source, error);
            const auto sourceTimeValid = !error;
            const auto destinationTime = std::filesystem::last_write_time(destination, error);
            if (!error && sourceSize == destinationSize && sourceTimeValid &&
                destinationTime == sourceTime)
            {
                return;
            }
        }

        std::string lastError;
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            std::filesystem::copy_file(
                source,
                destination,
                std::filesystem::copy_options::overwrite_existing,
                error);
            if (!error)
            {
                return;
            }
            lastError = error.message();
            error.clear();
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        throw ToolError(
            "无法 staging " + std::string{label} + " 文件 " +
            path_to_utf8(source) + " -> " + path_to_utf8(destination) +
            ": " + lastError);
    }

    void remove_all_within(
        const std::filesystem::path& allowedRoot,
        const std::filesystem::path& target,
        bool allowRoot)
    {
        const auto root = normalized_absolute(allowedRoot);
        const auto resolved = normalized_absolute(target);
        if ((!allowRoot && path_equal(root, resolved)) ||
            !path_is_within(root, resolved, allowRoot))
        {
            throw ToolError(
                "拒绝清理越界路径: " + path_to_utf8(resolved));
        }
        std::error_code error;
        std::filesystem::remove_all(resolved, error);
        if (error)
        {
            throw ToolError(
                "无法清理路径: " + path_to_utf8(resolved) + ": " + error.message());
        }
    }

    void remove_sidecars(
        const std::filesystem::path& directory,
        std::string_view baseName)
    {
        const std::array<std::string, 4> names{
            std::string{baseName} + ".lib",
            std::string{baseName} + ".exp",
            std::string{baseName} + ".ilk",
            "compile." + std::string{baseName} + ".pdb"};
        for (const auto& name : names)
        {
            std::error_code error;
            std::filesystem::remove(directory / path_from_utf8(name), error);
        }
    }

    bool is_safe_file_name(std::string_view value)
    {
        if (value.empty() || value == "." || value == "..")
        {
            return false;
        }
        if (value.find('/') != std::string_view::npos ||
            value.find('\\') != std::string_view::npos ||
            value.find(':') != std::string_view::npos ||
            value.find('\0') != std::string_view::npos)
        {
            return false;
        }
        const auto path = path_from_utf8(value);
        return !path.is_absolute() && !path.has_root_name() &&
            !path.has_root_directory() && path.filename() == path;
    }

    std::filesystem::path resolve_safe_relative_path(
        const std::filesystem::path& root,
        std::string_view relative,
        std::string_view label)
    {
        if (relative.empty())
        {
            throw ToolError(std::string{label} + " 不能为空");
        }
        const auto normalizedText = std::string{relative};
        if (normalizedText.front() == '/' || normalizedText.front() == '\\')
        {
            throw ToolError(
                std::string{label} + " 必须是相对路径: " + normalizedText);
        }
        const auto relativePath = path_from_utf8(normalizedText);
        if (relativePath.is_absolute() || relativePath.has_root_name() ||
            relativePath.has_root_directory())
        {
            throw ToolError(
                std::string{label} + " 必须是相对路径: " + normalizedText);
        }
        for (const auto& part : relativePath)
        {
            if (part == "." || part == ".." || part.empty())
            {
                throw ToolError(
                    std::string{label} + " 含非法路径段: " + normalizedText);
            }
        }
        const auto candidate = normalized_absolute(root / relativePath);
        if (!path_is_within(root, candidate, false))
        {
            throw ToolError(
                std::string{label} + " 越出允许目录: " + normalizedText);
        }
        return candidate;
    }

    std::string trim_ascii(std::string_view value)
    {
        std::size_t begin = 0;
        while (begin < value.size() &&
            (value[begin] == ' ' || value[begin] == '\t' ||
                value[begin] == '\r' || value[begin] == '\n'))
        {
            ++begin;
        }
        std::size_t end = value.size();
        while (end > begin &&
            (value[end - 1] == ' ' || value[end - 1] == '\t' ||
                value[end - 1] == '\r' || value[end - 1] == '\n'))
        {
            --end;
        }
        return std::string{value.substr(begin, end - begin)};
    }

    std::string to_lower_ascii(std::string value)
    {
        std::transform(
            value.begin(),
            value.end(),
            value.begin(),
            [](unsigned char character)
            {
                if (character >= 'A' && character <= 'Z')
                {
                    return static_cast<char>(character - 'A' + 'a');
                }
                return static_cast<char>(character);
            });
        return value;
    }

    bool parse_on_off(std::string_view value, std::string_view optionName)
    {
        const std::string lowered = to_lower_ascii(trim_ascii(value));
        if (lowered == "on" || lowered == "true" || lowered == "1")
        {
            return true;
        }
        if (lowered == "off" || lowered == "false" || lowered == "0")
        {
            return false;
        }
        throw UsageError(
            std::string{optionName} + " 只接受 ON/OFF: " + std::string{value});
    }

    std::vector<std::string> split_semicolon(std::string_view value)
    {
        std::vector<std::string> result;
        std::size_t start = 0;
        while (start <= value.size())
        {
            const auto separator = value.find(';', start);
            const auto part = trim_ascii(value.substr(
                start,
                separator == std::string_view::npos
                    ? value.size() - start
                    : separator - start));
            if (!part.empty())
            {
                result.push_back(part);
            }
            if (separator == std::string_view::npos)
            {
                break;
            }
            start = separator + 1;
        }
        return result;
    }

    std::string sha256_bytes(std::string_view bytes)
    {
        std::array<std::uint32_t, 8> hash{
            0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
            0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
        std::array<std::uint8_t, 64> block{};
        std::size_t blockSize = 0;
        std::uint64_t bitLength = 0;

        const auto transform = [&](const std::array<std::uint8_t, 64>& chunk)
        {
            std::array<std::uint32_t, 64> schedule{};
            for (std::size_t index = 0; index < 16; ++index)
            {
                schedule[index] =
                    (static_cast<std::uint32_t>(chunk[index * 4]) << 24U) |
                    (static_cast<std::uint32_t>(chunk[index * 4 + 1]) << 16U) |
                    (static_cast<std::uint32_t>(chunk[index * 4 + 2]) << 8U) |
                    static_cast<std::uint32_t>(chunk[index * 4 + 3]);
            }
            for (std::size_t index = 16; index < 64; ++index)
            {
                const auto s0 = rotate_right(schedule[index - 15], 7U) ^
                    rotate_right(schedule[index - 15], 18U) ^
                    (schedule[index - 15] >> 3U);
                const auto s1 = rotate_right(schedule[index - 2], 17U) ^
                    rotate_right(schedule[index - 2], 19U) ^
                    (schedule[index - 2] >> 10U);
                schedule[index] = schedule[index - 16] + s0 +
                    schedule[index - 7] + s1;
            }

            auto a = hash[0];
            auto b = hash[1];
            auto c = hash[2];
            auto d = hash[3];
            auto e = hash[4];
            auto f = hash[5];
            auto g = hash[6];
            auto h = hash[7];
            for (std::size_t index = 0; index < 64; ++index)
            {
                const auto sum1 = rotate_right(e, 6U) ^
                    rotate_right(e, 11U) ^ rotate_right(e, 25U);
                const auto choose = (e & f) ^ (~e & g);
                const auto temp1 = h + sum1 + choose +
                    kSha256RoundConstants[index] + schedule[index];
                const auto sum0 = rotate_right(a, 2U) ^
                    rotate_right(a, 13U) ^ rotate_right(a, 22U);
                const auto majority = (a & b) ^ (a & c) ^ (b & c);
                const auto temp2 = sum0 + majority;
                h = g;
                g = f;
                f = e;
                e = d + temp1;
                d = c;
                c = b;
                b = a;
                a = temp1 + temp2;
            }
            hash[0] += a;
            hash[1] += b;
            hash[2] += c;
            hash[3] += d;
            hash[4] += e;
            hash[5] += f;
            hash[6] += g;
            hash[7] += h;
        };

        for (const unsigned char character : bytes)
        {
            block[blockSize++] = static_cast<std::uint8_t>(character);
            if (blockSize == block.size())
            {
                transform(block);
                bitLength += 512U;
                blockSize = 0;
            }
        }
        bitLength += static_cast<std::uint64_t>(blockSize) * 8U;
        block[blockSize++] = 0x80U;
        if (blockSize > 56)
        {
            while (blockSize < 64)
            {
                block[blockSize++] = 0;
            }
            transform(block);
            blockSize = 0;
        }
        while (blockSize < 56)
        {
            block[blockSize++] = 0;
        }
        for (int shift = 56; shift >= 0; shift -= 8)
        {
            block[blockSize++] = static_cast<std::uint8_t>(
                (bitLength >> static_cast<unsigned int>(shift)) & 0xffU);
        }
        transform(block);

        std::array<std::uint8_t, 32> output{};
        for (std::size_t index = 0; index < hash.size(); ++index)
        {
            output[index * 4] =
                static_cast<std::uint8_t>((hash[index] >> 24U) & 0xffU);
            output[index * 4 + 1] =
                static_cast<std::uint8_t>((hash[index] >> 16U) & 0xffU);
            output[index * 4 + 2] =
                static_cast<std::uint8_t>((hash[index] >> 8U) & 0xffU);
            output[index * 4 + 3] =
                static_cast<std::uint8_t>(hash[index] & 0xffU);
        }
        return bytes_to_hex(output);
    }

    std::string sha256_file(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            throw ToolError("无法读取哈希文件: " + path_to_utf8(path));
        }
        std::array<char, 64 * 1024> buffer{};
        std::string content;
        while (stream)
        {
            stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto count = stream.gcount();
            if (count > 0)
            {
                content.append(buffer.data(), static_cast<std::size_t>(count));
            }
        }
        if (!stream.eof())
        {
            throw ToolError("读取哈希文件失败: " + path_to_utf8(path));
        }
        return sha256_bytes(content);
    }
}
