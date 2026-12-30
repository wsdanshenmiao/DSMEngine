#pragma once

#include "FrameworkTypes.h"
#include "MathCommon.h"
#include "SerializationValue.h"

#include <boost/pfr/core.hpp>
#include <boost/pfr/core_name.hpp>
#include <boost/pfr/tuple_size.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace DSM
{
    template <typename T>
    struct ValueCodec;

    namespace Detail
    {
        template <typename T>
        concept ArithmeticLike = std::is_arithmetic_v<std::remove_cvref_t<T>>;

        template <typename T>
        concept EnumLike = std::is_enum_v<std::remove_cvref_t<T>>;

        template <typename T>
        concept StringLike = std::same_as<std::remove_cvref_t<T>, std::string>;

        template <typename T>
        concept OptionalLike = requires(const std::remove_cvref_t<T>& value)
        {
            typename std::remove_cvref_t<T>::value_type;
            value.has_value();
            *value;
        };

        template <typename T>
        concept MapLike =
            requires
            {
                typename std::remove_cvref_t<T>::key_type;
                typename std::remove_cvref_t<T>::mapped_type;
            } &&
            std::ranges::input_range<std::remove_cvref_t<T>>;

        template <typename T>
        concept SequenceLike =
            std::ranges::input_range<std::remove_cvref_t<T>> &&
            !StringLike<T> &&
            !MapLike<T> &&
            !OptionalLike<T>;

        template <typename T>
        concept PfrAggregateLike =
            std::is_aggregate_v<std::remove_cvref_t<T>> &&
            requires
            {
                boost::pfr::tuple_size_v<std::remove_cvref_t<T>>;
            };

        template <typename T>
        concept HasAdlValueCodec =
            requires(const std::remove_cvref_t<T>& value)
            {
                {
                    dsm_serialize_value(value)
                } -> std::same_as<SerializationValue>;
            } &&
            requires(
                const SerializationValue& input,
                std::remove_cvref_t<T>& output)
            {
                {
                    dsm_deserialize_value(input, output)
                } -> std::same_as<bool>;
            };

        struct AdlValueTag {};
        struct ArithmeticValueTag {};
        struct EnumValueTag {};
        struct StringValueTag {};
        struct OptionalValueTag {};
        struct MapValueTag {};
        struct SequenceValueTag {};
        struct AggregateValueTag {};

        template <unsigned N>
        struct Priority : Priority<N - 1> {};

        template <>
        struct Priority<0> {};

        template <typename T>
            requires HasAdlValueCodec<T>
        AdlValueTag SelectValueCodecTag(Priority<8>);

        template <typename T>
            requires ArithmeticLike<T>
        ArithmeticValueTag SelectValueCodecTag(Priority<7>);

        template <typename T>
            requires EnumLike<T>
        EnumValueTag SelectValueCodecTag(Priority<6>);

        template <typename T>
            requires StringLike<T>
        StringValueTag SelectValueCodecTag(Priority<5>);

        template <typename T>
            requires OptionalLike<T>
        OptionalValueTag SelectValueCodecTag(Priority<4>);

        template <typename T>
            requires MapLike<T>
        MapValueTag SelectValueCodecTag(Priority<3>);

        template <typename T>
            requires SequenceLike<T>
        SequenceValueTag SelectValueCodecTag(Priority<2>);

        template <typename T>
            requires PfrAggregateLike<T>
        AggregateValueTag SelectValueCodecTag(Priority<1>);

        template <typename T>
        struct ValueCodecSelector
        {
            using Tag = decltype(
                SelectValueCodecTag<std::remove_cvref_t<T>>(Priority<8>{}));
        };

        template <typename Tag, typename T>
        struct ValueCodecImpl;

        inline std::string SortKey(const SerializationValue& value)
        {
            if(value.IsNull())
            {
                return "0:";
            }
            if(value.IsBoolean())
            {
                return value.AsBoolean() ? "1:1" : "1:0";
            }
            if(value.IsInteger())
            {
                return "2:" + std::to_string(value.AsInteger());
            }
            if(value.IsNumber())
            {
                return "3:" + std::to_string(value.AsNumber());
            }
            if(value.IsString())
            {
                return "4:" + value.AsString();
            }
            std::string result = value.IsArray() ? "5:" : "6:";
            if(value.IsArray())
            {
                for(const auto& element : value.AsArray())
                {
                    const std::string part = SortKey(element);
                    result += std::to_string(part.size());
                    result += ':';
                    result += part;
                }
            }
            else
            {
                for(const auto& [name, fieldValue] : value.AsObject())
                {
                    const std::string part = SortKey(fieldValue);
                    result += std::to_string(name.size());
                    result += ':';
                    result += name;
                    result += std::to_string(part.size());
                    result += ':';
                    result += part;
                }
            }
            return result;
        }

        template <typename T>
        bool EncodeIntegral(const T& value, SerializationValue& output)
        {
            if constexpr(std::same_as<std::remove_cvref_t<T>, bool>)
            {
                output = SerializationValue::Boolean(value);
            }
            else if constexpr(std::is_signed_v<T>)
            {
                output = SerializationValue::Integer(static_cast<std::int64_t>(value));
            }
            else
            {
                const auto unsignedValue = static_cast<std::uint64_t>(value);
                output = unsignedValue <= static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())
                    ? SerializationValue::Integer(static_cast<std::int64_t>(unsignedValue))
                    : SerializationValue::Unsigned(unsignedValue);
            }
            return true;
        }

        template <typename T>
        bool DecodeIntegral(const SerializationValue& input, T& output)
        {
            if constexpr(std::same_as<std::remove_cvref_t<T>, bool>)
            {
                if(!input.IsBoolean())
                {
                    return false;
                }
                output = input.AsBoolean();
                return true;
            }
            else if constexpr(std::is_signed_v<T>)
            {
                if(!input.IsInteger())
                {
                    return false;
                }
                const std::int64_t value = input.AsInteger();
                if(value < static_cast<std::int64_t>(std::numeric_limits<T>::min()) ||
                    value > static_cast<std::int64_t>(std::numeric_limits<T>::max()))
                {
                    return false;
                }
                output = static_cast<T>(value);
                return true;
            }
            else
            {
                if(!input.IsInteger())
                {
                    return false;
                }
                const std::uint64_t value = input.AsUnsigned();
                if(value > static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
                {
                    return false;
                }
                output = static_cast<T>(value);
                return true;
            }
        }

        template <typename T>
        struct ValueCodecImpl<ArithmeticValueTag, T>
        {
            static bool Encode(const T& value, SerializationValue& output)
            {
                if constexpr(std::same_as<std::remove_cvref_t<T>, bool> ||
                    std::is_integral_v<T>)
                {
                    return EncodeIntegral(value, output);
                }
                else
                {
                    output = SerializationValue::Floating(static_cast<double>(value));
                    return true;
                }
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if constexpr(std::same_as<std::remove_cvref_t<T>, bool> ||
                    std::is_integral_v<T>)
                {
                    return DecodeIntegral(input, output);
                }
                else
                {
                    if(!input.IsNumber())
                    {
                        return false;
                    }
                    const double value = input.AsNumber();
                    if(!std::isfinite(value) ||
                        value < -static_cast<double>(std::numeric_limits<T>::max()) ||
                        value > static_cast<double>(std::numeric_limits<T>::max()))
                    {
                        return false;
                    }
                    output = static_cast<T>(value);
                    return true;
                }
            }
        };

        template <typename T>
        struct ValueCodecImpl<EnumValueTag, T>
        {
            using Underlying = std::underlying_type_t<T>;

            static bool Encode(const T& value, SerializationValue& output)
            {
                return ValueCodec<Underlying>::Encode(
                    static_cast<Underlying>(value),
                    output);
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                Underlying value{};
                if(!ValueCodec<Underlying>::Decode(input, value))
                {
                    return false;
                }
                output = static_cast<T>(value);
                return true;
            }
        };

        template <typename T>
        struct ValueCodecImpl<StringValueTag, T>
        {
            static bool Encode(const T& value, SerializationValue& output)
            {
                output = SerializationValue::String(value);
                return true;
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if(!input.IsString())
                {
                    return false;
                }
                output = input.AsString();
                return true;
            }
        };

        template <typename T>
        struct ValueCodecImpl<OptionalValueTag, T>
        {
            using Element = typename T::value_type;

            static bool Encode(const T& value, SerializationValue& output)
            {
                if(!value.has_value())
                {
                    output = SerializationValue::Null();
                    return true;
                }
                return ValueCodec<Element>::Encode(*value, output);
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if(input.IsNull())
                {
                    output.reset();
                    return true;
                }
                Element value{};
                if(!ValueCodec<Element>::Decode(input, value))
                {
                    return false;
                }
                output = std::move(value);
                return true;
            }
        };

        template <typename T>
        struct ValueCodecImpl<MapValueTag, T>
        {
            using Key = typename T::key_type;
            using Mapped = typename T::mapped_type;

            static bool Encode(const T& value, SerializationValue& output)
            {
                std::vector<std::pair<std::string, SerializationValue>> entries{};
                entries.reserve(value.size());
                for(const auto& [key, mappedValue] : value)
                {
                    SerializationValue encodedKey{};
                    SerializationValue encodedValue{};
                    if(!ValueCodec<Key>::Encode(key, encodedKey) ||
                        !ValueCodec<Mapped>::Encode(mappedValue, encodedValue))
                    {
                        return false;
                    }
                    entries.emplace_back(SortKey(encodedKey), SerializationValue::ArrayValue({
                        std::move(encodedKey),
                        std::move(encodedValue)}));
                }
                std::sort(
                    entries.begin(),
                    entries.end(),
                    [](const auto& lhs, const auto& rhs)
                    {
                        return lhs.first < rhs.first;
                    });
                SerializationValue::Array array{};
                array.reserve(entries.size());
                for(auto& entry : entries)
                {
                    array.push_back(std::move(entry.second));
                }
                output = SerializationValue::ArrayValue(std::move(array));
                return true;
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if(!input.IsArray())
                {
                    return false;
                }
                T result{};
                for(const auto& entry : input.AsArray())
                {
                    if(!entry.IsArray() || entry.AsArray().size() != 2)
                    {
                        return false;
                    }
                    Key key{};
                    Mapped mappedValue{};
                    if(!ValueCodec<Key>::Decode(entry.AsArray()[0], key) ||
                        !ValueCodec<Mapped>::Decode(entry.AsArray()[1], mappedValue))
                    {
                        return false;
                    }
                    result.emplace(std::move(key), std::move(mappedValue));
                }
                output = std::move(result);
                return true;
            }
        };

        template <typename T>
        struct ValueCodecImpl<SequenceValueTag, T>
        {
            using Element = typename T::value_type;

            static bool Encode(const T& value, SerializationValue& output)
            {
                SerializationValue::Array array{};
                for(const auto& element : value)
                {
                    SerializationValue encoded{};
                    if(!ValueCodec<std::remove_cvref_t<Element>>::Encode(
                           element,
                           encoded))
                    {
                        return false;
                    }
                    array.push_back(std::move(encoded));
                }
                output = SerializationValue::ArrayValue(std::move(array));
                return true;
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if(!input.IsArray())
                {
                    return false;
                }
                std::vector<std::remove_cvref_t<Element>> values{};
                values.reserve(input.AsArray().size());
                for(const auto& element : input.AsArray())
                {
                    std::remove_cvref_t<Element> value{};
                    if(!ValueCodec<std::remove_cvref_t<Element>>::Decode(
                           element,
                           value))
                    {
                        return false;
                    }
                    values.push_back(std::move(value));
                }

                if constexpr(requires
                    {
                        output.clear();
                        output.push_back(std::move(values.front()));
                    })
                {
                    output.clear();
                    for(auto& value : values)
                    {
                        output.push_back(std::move(value));
                    }
                }
                else
                {
                    if(values.size() != output.size())
                    {
                        return false;
                    }
                    size_t index = 0;
                    for(auto& value : output)
                    {
                        value = std::move(values[index++]);
                    }
                }
                return true;
            }
        };

        template <typename T, std::size_t Index>
        bool EncodeAggregateField(
            const T& value,
            SerializationValue::Object& output)
        {
            using Field = std::remove_cvref_t<decltype(
                boost::pfr::get<Index>(value))>;
            SerializationValue encoded{};
            if(!ValueCodec<Field>::Encode(
                   boost::pfr::get<Index>(value),
                   encoded))
            {
                return false;
            }
            output.emplace_back(
                std::string{boost::pfr::get_name<Index, T>()},
                std::move(encoded));
            return true;
        }

        template <typename T, std::size_t... Indices>
        bool EncodeAggregateFields(
            const T& value,
            SerializationValue::Object& output,
            std::index_sequence<Indices...>)
        {
            bool result = true;
            ((result = result && EncodeAggregateField<T, Indices>(value, output)), ...);
            return result;
        }

        template <typename T, std::size_t Index>
        bool DecodeAggregateField(
            const SerializationValue::Object& input,
            T& output)
        {
            using Field = std::remove_cvref_t<decltype(
                boost::pfr::get<Index>(output))>;
            const std::string_view name = boost::pfr::get_name<Index, T>();
            for(const auto& [fieldName, value] : input)
            {
                if(fieldName == name)
                {
                    return ValueCodec<Field>::Decode(
                        value,
                        boost::pfr::get<Index>(output));
                }
            }
            return true;
        }

        template <typename T, std::size_t... Indices>
        bool DecodeAggregateFields(
            const SerializationValue::Object& input,
            T& output,
            std::index_sequence<Indices...>)
        {
            bool result = true;
            ((result = result && DecodeAggregateField<T, Indices>(input, output)), ...);
            return result;
        }

        template <typename T>
        struct ValueCodecImpl<AggregateValueTag, T>
        {
            static bool Encode(const T& value, SerializationValue& output)
            {
                SerializationValue::Object fields{};
                if(!EncodeAggregateFields(
                       value,
                       fields,
                       std::make_index_sequence<boost::pfr::tuple_size_v<T>>{}))
                {
                    return false;
                }
                output = SerializationValue::ObjectValue(std::move(fields));
                return true;
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                if(!input.IsObject())
                {
                    return false;
                }
                T result{};
                if(!DecodeAggregateFields(
                       input.AsObject(),
                       result,
                       std::make_index_sequence<boost::pfr::tuple_size_v<T>>{}))
                {
                    return false;
                }
                output = std::move(result);
                return true;
            }
        };

        template <typename T>
        struct ValueCodecImpl<AdlValueTag, T>
        {
            static bool Encode(const T& value, SerializationValue& output)
            {
                output = dsm_serialize_value(value);
                return true;
            }

            static bool Decode(const SerializationValue& input, T& output)
            {
                return dsm_deserialize_value(input, output);
            }
        };
    }

    template <typename T>
    struct ValueCodec
    {
        static bool Encode(
            const std::remove_cvref_t<T>& value,
            SerializationValue& output)
        {
            using Clean = std::remove_cvref_t<T>;
            using Tag = typename Detail::ValueCodecSelector<Clean>::Tag;
            return Detail::ValueCodecImpl<Tag, Clean>::Encode(value, output);
        }

        static bool Decode(
            const SerializationValue& input,
            std::remove_cvref_t<T>& output)
        {
            using Clean = std::remove_cvref_t<T>;
            using Tag = typename Detail::ValueCodecSelector<Clean>::Tag;
            return Detail::ValueCodecImpl<Tag, Clean>::Decode(input, output);
        }
    };

    template <typename T>
    requires(
        std::same_as<T, Math::Vector2> ||
        std::same_as<T, Math::Vector3> ||
        std::same_as<T, Math::Vector4> ||
        std::same_as<T, Math::Quaternion>)
    struct ValueCodec<T>
    {
        static constexpr std::size_t Dimension =
            std::same_as<T, Math::Vector2> ? 2 :
            std::same_as<T, Math::Vector3> ? 3 : 4;

        static bool Encode(const T& value, SerializationValue& output)
        {
            SerializationValue::Array array{};
            array.reserve(Dimension);
            for(std::size_t index = 0; index < Dimension; ++index)
            {
                array.push_back(SerializationValue::Floating(
                    static_cast<double>(value.Get(index))));
            }
            output = SerializationValue::ArrayValue(std::move(array));
            return true;
        }

        static bool Decode(const SerializationValue& input, T& output)
        {
            if(!input.IsArray() || input.AsArray().size() != Dimension)
            {
                return false;
            }
            std::array<float, 4> values{};
            for(std::size_t index = 0; index < Dimension; ++index)
            {
                if(!input.AsArray()[index].IsNumber())
                {
                    return false;
                }
                values[index] = static_cast<float>(
                    input.AsArray()[index].AsNumber());
            }
            if constexpr(std::same_as<T, Math::Vector2>)
            {
                output = T{values[0], values[1]};
            }
            else if constexpr(std::same_as<T, Math::Vector3>)
            {
                output = T{values[0], values[1], values[2]};
            }
            else
            {
                output = T{values[0], values[1], values[2], values[3]};
            }
            return true;
        }
    };

    template <>
    struct ValueCodec<Math::Matrix4>
    {
        static bool Encode(const Math::Matrix4& value, SerializationValue& output)
        {
            SerializationValue::Array array{};
            array.reserve(16);
            for(std::size_t row = 0; row < 4; ++row)
            {
                for(std::size_t column = 0; column < 4; ++column)
                {
                    array.push_back(SerializationValue::Floating(
                        static_cast<double>(value.Get(row, column))));
                }
            }
            output = SerializationValue::ArrayValue(std::move(array));
            return true;
        }

        static bool Decode(const SerializationValue& input, Math::Matrix4& output)
        {
            if(!input.IsArray() || input.AsArray().size() != 16)
            {
                return false;
            }
            Math::Matrix4 result{};
            std::size_t index = 0;
            for(std::size_t row = 0; row < 4; ++row)
            {
                for(std::size_t column = 0; column < 4; ++column)
                {
                    const auto& element = input.AsArray()[index++];
                    if(!element.IsNumber())
                    {
                        return false;
                    }
                    result.Set(
                        row,
                        column,
                        static_cast<float>(element.AsNumber()));
                }
            }
            output = result;
            return true;
        }
    };
}
