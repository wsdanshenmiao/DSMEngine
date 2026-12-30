#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace DSM
{
    // 与具体文本格式无关的组件值树，顺序由写入方保证。
    class SerializationValue final
    {
    public:
        using Array = std::vector<SerializationValue>;
        using Object = std::vector<std::pair<std::string, SerializationValue>>;

    private:
        using Storage = std::variant<
            std::monostate,
            bool,
            std::int64_t,
            std::uint64_t,
            double,
            std::string,
            Array,
            Object>;

    public:
        SerializationValue() = default;

        static SerializationValue Null() { return {}; }
        static SerializationValue Boolean(bool value)
        {
            SerializationValue result;
            result.m_Storage = value;
            return result;
        }
        static SerializationValue Integer(std::int64_t value)
        {
            SerializationValue result;
            result.m_Storage = value;
            return result;
        }
        static SerializationValue Unsigned(std::uint64_t value)
        {
            SerializationValue result;
            result.m_Storage = value;
            return result;
        }
        static SerializationValue Floating(double value)
        {
            SerializationValue result;
            result.m_Storage = value;
            return result;
        }
        static SerializationValue String(std::string value)
        {
            SerializationValue result;
            result.m_Storage = std::move(value);
            return result;
        }
        static SerializationValue ArrayValue(Array value)
        {
            SerializationValue result;
            result.m_Storage = std::move(value);
            return result;
        }
        static SerializationValue ObjectValue(Object value)
        {
            SerializationValue result;
            result.m_Storage = std::move(value);
            return result;
        }

        bool IsNull() const noexcept { return std::holds_alternative<std::monostate>(m_Storage); }
        bool IsBoolean() const noexcept { return std::holds_alternative<bool>(m_Storage); }
        bool IsInteger() const noexcept
        {
            return std::holds_alternative<std::int64_t>(m_Storage) ||
                std::holds_alternative<std::uint64_t>(m_Storage);
        }
        bool IsNumber() const noexcept { return IsInteger() || std::holds_alternative<double>(m_Storage); }
        bool IsString() const noexcept { return std::holds_alternative<std::string>(m_Storage); }
        bool IsArray() const noexcept { return std::holds_alternative<Array>(m_Storage); }
        bool IsObject() const noexcept { return std::holds_alternative<Object>(m_Storage); }

        bool AsBoolean() const { return std::get<bool>(m_Storage); }
        std::int64_t AsInteger() const
        {
            if(const auto* value = std::get_if<std::int64_t>(&m_Storage))
            {
                return *value;
            }
            return static_cast<std::int64_t>(std::get<std::uint64_t>(m_Storage));
        }
        std::uint64_t AsUnsigned() const
        {
            if(const auto* value = std::get_if<std::uint64_t>(&m_Storage))
            {
                return *value;
            }
            return static_cast<std::uint64_t>(std::get<std::int64_t>(m_Storage));
        }
        double AsNumber() const
        {
            if(const auto* signedValue = std::get_if<std::int64_t>(&m_Storage))
            {
                return static_cast<double>(*signedValue);
            }
            if(const auto* unsignedValue = std::get_if<std::uint64_t>(&m_Storage))
            {
                return static_cast<double>(*unsignedValue);
            }
            return std::get<double>(m_Storage);
        }
        const std::string& AsString() const { return std::get<std::string>(m_Storage); }
        const Array& AsArray() const { return std::get<Array>(m_Storage); }
        const Object& AsObject() const { return std::get<Object>(m_Storage); }

        const SerializationValue* Find(std::string_view key) const noexcept
        {
            if(!IsObject())
            {
                return nullptr;
            }
            for(const auto& [fieldName, value] : AsObject())
            {
                if(fieldName == key)
                {
                    return &value;
                }
            }
            return nullptr;
        }

        const Storage& StorageValue() const noexcept { return m_Storage; }

        bool operator==(const SerializationValue&) const = default;

    private:
        Storage m_Storage{};
    };
}
