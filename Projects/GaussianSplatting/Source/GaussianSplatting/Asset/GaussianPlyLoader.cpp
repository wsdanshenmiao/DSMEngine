#include "Asset/GaussianPlyLoader.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <format>
#include <limits>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace DSM::GaussianSplatting {
namespace {

    enum class PlyFormat
    {
        Invalid,
        Ascii,
        BinaryLittleEndian
    };

    enum class ScalarType
    {
        Int8,
        UInt8,
        Int16,
        UInt16,
        Int32,
        UInt32,
        Float32,
        Float64
    };

    struct PlyProperty
    {
        std::string name{};
        ScalarType type = ScalarType::Float32;
    };

    struct PlyHeader
    {
        PlyFormat format = PlyFormat::Invalid;
        uint64_t vertexCount = 0;
        std::vector<PlyProperty> properties{};
    };

    size_t ScalarSize(ScalarType type)
    {
        switch (type) {
        case ScalarType::Int8:
        case ScalarType::UInt8:
            return 1;
        case ScalarType::Int16:
        case ScalarType::UInt16:
            return 2;
        case ScalarType::Int32:
        case ScalarType::UInt32:
        case ScalarType::Float32:
            return 4;
        case ScalarType::Float64:
            return 8;
        }
        return 0;
    }

    std::expected<ScalarType, std::string> ParseScalarType(std::string_view value)
    {
        if (value == "char" || value == "int8") return ScalarType::Int8;
        if (value == "uchar" || value == "uint8") return ScalarType::UInt8;
        if (value == "short" || value == "int16") return ScalarType::Int16;
        if (value == "ushort" || value == "uint16") return ScalarType::UInt16;
        if (value == "int" || value == "int32") return ScalarType::Int32;
        if (value == "uint" || value == "uint32") return ScalarType::UInt32;
        if (value == "float" || value == "float32") return ScalarType::Float32;
        if (value == "double" || value == "float64") return ScalarType::Float64;
        return std::unexpected(std::format("不支持的 PLY 标量类型: {}", value));
    }

    template <typename T>
    double ReadLittleEndian(const uint8_t* data)
    {
        T value{};
        std::memcpy(&value, data, sizeof(T));
        return static_cast<double>(value);
    }

    double ReadBinaryScalar(const uint8_t* data, ScalarType type)
    {
        switch (type) {
        case ScalarType::Int8: return ReadLittleEndian<int8_t>(data);
        case ScalarType::UInt8: return ReadLittleEndian<uint8_t>(data);
        case ScalarType::Int16: return ReadLittleEndian<int16_t>(data);
        case ScalarType::UInt16: return ReadLittleEndian<uint16_t>(data);
        case ScalarType::Int32: return ReadLittleEndian<int32_t>(data);
        case ScalarType::UInt32: return ReadLittleEndian<uint32_t>(data);
        case ScalarType::Float32: return ReadLittleEndian<float>(data);
        case ScalarType::Float64: return ReadLittleEndian<double>(data);
        }
        return 0.0;
    }

    std::expected<PlyHeader, std::string> ReadHeader(std::ifstream& input)
    {
        std::string line{};
        if (!std::getline(input, line)) {
            return std::unexpected("PLY 文件为空。");
        }
        line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
        if (line != "ply") {
            return std::unexpected("文件头不是 PLY。");
        }

        PlyHeader header{};
        bool inVertexElement = false;
        while (std::getline(input, line)) {
            line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
            std::istringstream stream{line};
            std::string keyword{};
            stream >> keyword;
            if (keyword.empty() || keyword == "comment" || keyword == "obj_info") {
                continue;
            }
            if (keyword == "format") {
                std::string format{};
                std::string version{};
                stream >> format >> version;
                if (format == "ascii") header.format = PlyFormat::Ascii;
                else if (format == "binary_little_endian") header.format = PlyFormat::BinaryLittleEndian;
                else if (format == "binary_big_endian") {
                    return std::unexpected("当前不支持 binary_big_endian PLY。");
                }
                else {
                    return std::unexpected(std::format("不支持的 PLY format: {}", format));
                }
                continue;
            }
            if (keyword == "element") {
                std::string elementName{};
                uint64_t count = 0;
                stream >> elementName >> count;
                if (!stream) {
                    return std::unexpected("PLY element 行无效。");
                }
                if (elementName == "vertex") {
                    header.vertexCount = count;
                    inVertexElement = true;
                }
                else {
                    return std::unexpected(
                        std::format("当前只支持 vertex element，发现: {}", elementName));
                }
                continue;
            }
            if (keyword == "property") {
                if (!inVertexElement) {
                    return std::unexpected("PLY property 出现在 vertex element 之前。");
                }
                std::string typeName{};
                stream >> typeName;
                if (typeName == "list") {
                    return std::unexpected("当前不支持 PLY list property。");
                }
                std::string propertyName{};
                stream >> propertyName;
                auto type = ParseScalarType(typeName);
                if (!type) {
                    return std::unexpected(type.error());
                }
                header.properties.push_back({propertyName, *type});
                continue;
            }
            if (keyword == "end_header") {
                break;
            }
        }

        if (header.format == PlyFormat::Invalid) {
            return std::unexpected("PLY header 缺少 format。");
        }
        if (header.vertexCount == 0) {
            return std::unexpected("PLY vertex 数量为 0。");
        }
        if (header.vertexCount > 20'000'000) {
            return std::unexpected("PLY vertex 数量超过 2000 万上限。");
        }
        if (header.properties.empty()) {
            return std::unexpected("PLY vertex 没有 property。");
        }
        return header;
    }

    std::expected<size_t, std::string> FindRequiredProperty(
        const std::unordered_map<std::string, size_t>& propertyMap,
        std::string_view name)
    {
        const auto iterator = propertyMap.find(std::string{name});
        if (iterator == propertyMap.end()) {
            return std::unexpected(std::format("PLY 缺少属性: {}", name));
        }
        return iterator->second;
    }

    float Sigmoid(double value)
    {
        if (value >= 0.0) {
            return static_cast<float>(1.0 / (1.0 + std::exp(-value)));
        }
        const double exponential = std::exp(value);
        return static_cast<float>(exponential / (1.0 + exponential));
    }

    bool IsFinite(double value)
    {
        return std::isfinite(value);
    }

}

    std::expected<GaussianScene, std::string> LoadGaussianPly(
        const std::filesystem::path& filename,
        const GaussianPlyLoadOptions& options)
    {
        std::ifstream input{filename, std::ios::binary};
        if (!input) {
            return std::unexpected(
                std::format("无法打开 Gaussian PLY: {}", filename.string()));
        }

        auto headerResult = ReadHeader(input);
        if (!headerResult) {
            return std::unexpected(headerResult.error());
        }
        const PlyHeader& header = *headerResult;

        std::unordered_map<std::string, size_t> propertyMap{};
        for (size_t index = 0; index < header.properties.size(); ++index) {
            if (!propertyMap.emplace(header.properties[index].name, index).second) {
                return std::unexpected(
                    std::format("PLY 属性重复: {}", header.properties[index].name));
            }
        }

        std::array<size_t, 3> positionIndices{};
        std::array<size_t, 3> dcIndices{};
        std::array<size_t, 3> scaleIndices{};
        std::array<size_t, 4> rotationIndices{};
        for (size_t axis = 0; axis < positionIndices.size(); ++axis) {
            const char* names[] = {"x", "y", "z"};
            auto result = FindRequiredProperty(propertyMap, names[axis]);
            if (!result) return std::unexpected(result.error());
            positionIndices[axis] = *result;
        }
        for (size_t channel = 0; channel < dcIndices.size(); ++channel) {
            const auto name = std::format("f_dc_{}", channel);
            auto result = FindRequiredProperty(propertyMap, name);
            if (!result) return std::unexpected(result.error());
            dcIndices[channel] = *result;
        }
        auto opacityIndex = FindRequiredProperty(propertyMap, "opacity");
        if (!opacityIndex) return std::unexpected(opacityIndex.error());
        for (size_t axis = 0; axis < scaleIndices.size(); ++axis) {
            const auto name = std::format("scale_{}", axis);
            auto result = FindRequiredProperty(propertyMap, name);
            if (!result) return std::unexpected(result.error());
            scaleIndices[axis] = *result;
        }
        for (size_t component = 0; component < rotationIndices.size(); ++component) {
            const auto name = std::format("rot_{}", component);
            auto result = FindRequiredProperty(propertyMap, name);
            if (!result) return std::unexpected(result.error());
            rotationIndices[component] = *result;
        }

        std::vector<size_t> restIndices{};
        while (propertyMap.contains(std::format("f_rest_{}", restIndices.size()))) {
            restIndices.push_back(
                propertyMap.at(std::format("f_rest_{}", restIndices.size())));
        }
        const size_t restCount = restIndices.size();
        uint32_t shDegree = 0;
        if (restCount == 0) shDegree = 0;
        else if (restCount == 9) shDegree = 1;
        else if (restCount == 27) shDegree = 2;
        else if (restCount == 45) shDegree = 3;
        else {
            return std::unexpected(
                std::format("f_rest 系数数量无效: {}，期望 0/9/27/45。", restCount));
        }
        const size_t shCoefficientCount = (size_t(shDegree) + 1) * (size_t(shDegree) + 1);
        if (restCount != 3 * (shCoefficientCount - 1)) {
            return std::unexpected("SH 系数数量与阶数不匹配。");
        }

        GaussianScene scene{};
        scene.SetShDegree(shDegree);
        auto& gaussians = scene.GetGaussians();
        gaussians.resize(size_t(header.vertexCount));

        size_t recordSize = 0;
        for (const auto& property : header.properties) {
            recordSize += ScalarSize(property.type);
        }
        if (header.format == PlyFormat::BinaryLittleEndian && recordSize == 0) {
            return std::unexpected("PLY binary record size 为 0。");
        }

        std::vector<double> values(header.properties.size());
        std::vector<uint8_t> binaryRecord(recordSize);
        for (size_t vertexIndex = 0; vertexIndex < header.vertexCount; ++vertexIndex) {
            if (header.format == PlyFormat::Ascii) {
                std::string line{};
                do
                {
                    if (!std::getline(input, line)) {
                        return std::unexpected(
                            std::format("PLY ASCII 数据提前结束，顶点 {}", vertexIndex));
                    }
                    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
                } while (line.find_first_not_of(" \t") == std::string::npos);

                std::istringstream row{line};
                for (size_t propertyIndex = 0; propertyIndex < values.size(); ++propertyIndex) {
                    if (!(row >> values[propertyIndex])) {
                        return std::unexpected(
                            std::format("PLY ASCII 顶点 {} 属性数量不足。", vertexIndex));
                    }
                }
            }
            else {
                if (!input.read(
                        reinterpret_cast<char*>(binaryRecord.data()),
                        static_cast<std::streamsize>(binaryRecord.size()))) {
                    return std::unexpected(
                        std::format("PLY binary 数据提前结束，顶点 {}", vertexIndex));
                }
                size_t offset = 0;
                for (size_t propertyIndex = 0;
                     propertyIndex < header.properties.size();
                     ++propertyIndex) {
                    values[propertyIndex] = ReadBinaryScalar(
                        binaryRecord.data() + offset,
                        header.properties[propertyIndex].type);
                    offset += ScalarSize(header.properties[propertyIndex].type);
                }
            }

            for (double value : values) {
                if (!IsFinite(value)) {
                    return std::unexpected(
                        std::format("PLY 顶点 {} 包含非有限值。", vertexIndex));
                }
            }

            GaussianCpu gaussian{};
            float x = static_cast<float>(values[positionIndices[0]]);
            const float y = static_cast<float>(values[positionIndices[1]]);
            const float z = static_cast<float>(values[positionIndices[2]]);
            if (options.flipY) {
                gaussian.base.center = Math::Vector4{x, -y, z, 1.0f};
            }
            else {
                gaussian.base.center = Math::Vector4{x, y, z, 1.0f};
            }

            const double quaternionLength = std::sqrt(
                values[rotationIndices[0]] * values[rotationIndices[0]] +
                values[rotationIndices[1]] * values[rotationIndices[1]] +
                values[rotationIndices[2]] * values[rotationIndices[2]] +
                values[rotationIndices[3]] * values[rotationIndices[3]]);
            if (quaternionLength < 1e-8) {
                return std::unexpected(
                    std::format("PLY 顶点 {} 四元数长度接近 0。", vertexIndex));
            }
            const double inverseQuaternionLength = 1.0 / quaternionLength;
            float rotationX = static_cast<float>(
                values[rotationIndices[1]] * inverseQuaternionLength);
            const float rotationY = static_cast<float>(
                values[rotationIndices[2]] * inverseQuaternionLength);
            float rotationZ = static_cast<float>(
                values[rotationIndices[3]] * inverseQuaternionLength);
            const float rotationW = static_cast<float>(
                values[rotationIndices[0]] * inverseQuaternionLength);
            if (options.flipY) {
                // 对 Y 轴做镜像时，旋转轴作为轴向量还要乘上 C 的行列式。
                rotationX = -rotationX;
                rotationZ = -rotationZ;
            }
            gaussian.base.rotation = Math::Vector4{
                rotationX,
                rotationY,
                rotationZ,
                rotationW};

            const std::array<float, 3> scales = {
                static_cast<float>(std::exp(values[scaleIndices[0]])),
                static_cast<float>(std::exp(values[scaleIndices[1]])),
                static_cast<float>(std::exp(values[scaleIndices[2]]))};
            if (!std::isfinite(scales[0]) || !std::isfinite(scales[1]) ||
                !std::isfinite(scales[2]) ||
                scales[0] <= 0.0f || scales[1] <= 0.0f || scales[2] <= 0.0f) {
                return std::unexpected(
                    std::format("PLY 顶点 {} 的激活尺度无效。", vertexIndex));
            }
            gaussian.base.scaleOpacity = Math::Vector4{
                scales[0],
                scales[1],
                scales[2],
                Sigmoid(values[*opacityIndex])};

            gaussian.sh.coefficients[0] = Math::Vector4{
                static_cast<float>(values[dcIndices[0]]),
                static_cast<float>(values[dcIndices[1]]),
                static_cast<float>(values[dcIndices[2]]),
                0.0f};
            if (shCoefficientCount > 1) {
                const size_t coefficientsPerChannel = shCoefficientCount - 1;
                for (size_t coefficient = 1; coefficient < shCoefficientCount; ++coefficient) {
                    gaussian.sh.coefficients[coefficient] = Math::Vector4{
                        static_cast<float>(values[restIndices[coefficient - 1]]),
                        static_cast<float>(values[restIndices[
                            coefficientsPerChannel + coefficient - 1]]),
                        static_cast<float>(values[restIndices[
                            2 * coefficientsPerChannel + coefficient - 1]]),
                        0.0f};
                }
            }

            gaussians[vertexIndex] = gaussian;
        }

        scene.RecomputeBounds();
        return scene;
    }

}

