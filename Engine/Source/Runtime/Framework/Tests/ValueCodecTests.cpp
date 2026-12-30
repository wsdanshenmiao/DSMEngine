#include "ComponentReflection.h"
#include "ValueCodec.h"

#include <array>
#include <cassert>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace DSM::Tests
{
    struct Item
    {
        std::string id{};
        int count{};
    };

    struct Inventory
    {
        std::string ownerName{};
        std::vector<Item> items{};
        std::unordered_map<std::string, float> cooldowns{};
        std::optional<Item> equipment{};

        bool IsEmpty() const { return items.empty(); }
    };

    struct WeaponId
    {
        int value{};
    };

    SerializationValue dsm_serialize_value(const WeaponId& value)
    {
        return SerializationValue::Integer(value.value);
    }

    bool dsm_deserialize_value(
        const SerializationValue& input,
        WeaponId& output)
    {
        if(!input.IsInteger())
        {
            return false;
        }
        output.value = static_cast<int>(input.AsInteger());
        return true;
    }

    struct WithAdl
    {
        WeaponId weapon{};
    };

    struct WithMethod
    {
        int value{};
        int Get() const { return value; }
    };

    struct NotAggregate
    {
        NotAggregate() = default;
        int value{};

    private:
        int hidden{};
    };
}

int main()
{
    using namespace DSM;
    using namespace DSM::Tests;

    static_assert(ComponentRegistration::Detail::ReflectedComponent<Inventory>);
    static_assert(ComponentRegistration::Detail::ReflectedComponent<WithMethod>);
    static_assert(!std::is_aggregate_v<NotAggregate>);

    Inventory source{};
    source.ownerName = "Player";
    source.items = {{"sword", 1}, {"potion", 3}};
    source.cooldowns.emplace("dash", 2.5f);
    source.equipment = Item{"helmet", 1};

    SerializationValue encoded{};
    assert(ValueCodec<Inventory>::Encode(source, encoded));
    assert(encoded.IsObject());
    assert(encoded.Find("ownerName") != nullptr);
    Inventory restored{};
    assert(ValueCodec<Inventory>::Decode(encoded, restored));
    assert(restored.ownerName == source.ownerName);
    assert(restored.items.size() == source.items.size());
    assert(restored.cooldowns == source.cooldowns);
    assert(restored.equipment.has_value());

    WithAdl adlSource{{42}};
    SerializationValue adlEncoded{};
    assert(ValueCodec<WithAdl>::Encode(adlSource, adlEncoded));
    WithAdl adlRestored{};
    assert(ValueCodec<WithAdl>::Decode(adlEncoded, adlRestored));
    assert(adlRestored.weapon.value == 42);

    using IntArray = std::array<int, 3>;
    IntArray sequence{1, 2, 3};
    SerializationValue sequenceEncoded{};
    assert(ValueCodec<IntArray>::Encode(
        sequence,
        sequenceEncoded));
    assert(sequenceEncoded.IsArray());
    IntArray sequenceRestored{};
    assert(ValueCodec<IntArray>::Decode(
        sequenceEncoded,
        sequenceRestored));
    assert(sequence == sequenceRestored);

    Math::Vector3 vector{1.0f, 2.0f, 3.0f};
    SerializationValue vectorEncoded{};
    assert(ValueCodec<Math::Vector3>::Encode(vector, vectorEncoded));
    Math::Vector3 vectorRestored{};
    assert(ValueCodec<Math::Vector3>::Decode(
        vectorEncoded,
        vectorRestored));
    assert((vectorRestored - vector).NearZero());
    return 0;
}
