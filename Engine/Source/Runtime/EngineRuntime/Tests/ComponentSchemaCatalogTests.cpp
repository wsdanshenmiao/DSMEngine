#include "ComponentSchemaCatalog.h"

#include <cassert>
#include <cstdint>
#include <typeinfo>

namespace
{
    using namespace DSM;
    using namespace DSM::ComponentRegistration;
    using namespace DSM::Runtime::Detail;

    void* DummyEmplace(void*, std::uint32_t, void*, bool)
    {
        return nullptr;
    }

    void* DummyTryGet(void*, std::uint32_t) noexcept
    {
        return nullptr;
    }

    bool DummyRemove(void*, std::uint32_t)
    {
        return false;
    }

    std::uint32_t DummyDestroy(void*)
    {
        return 0;
    }

    bool DummyEncode(const void*, SerializationValue&)
    {
        return true;
    }

    bool DummyValidate(const SerializationValue&)
    {
        return true;
    }

    bool DummyDecode(void*, std::uint32_t, const SerializationValue&, bool)
    {
        return true;
    }

    ComponentSchemaDescriptor Make(
        std::string_view owner,
        std::string_view local,
        std::type_index type)
    {
        return ComponentSchemaDescriptor{
            MakeComponentTypeId(owner, local),
            type,
            std::string{owner},
            std::string{local},
            true,
            ComponentRuntimeOps{
                &DummyEmplace,
                &DummyTryGet,
                &DummyRemove,
                &DummyDestroy},
            ComponentPersistenceOps{
                &DummyEncode,
                &DummyValidate,
                &DummyDecode}};
    }
}

int main()
{
    ComponentSchemaCatalog catalog{};
    assert(catalog.Register(Make("owner.a", "same", typeid(int))) ==
        ComponentSchemaRegistrationResult::Ok);
    assert(catalog.Register(Make("owner.b", "same", typeid(float))) ==
        ComponentSchemaRegistrationResult::Ok);

    assert(catalog.Register(Make("owner.a", "same", typeid(short))) ==
        ComponentSchemaRegistrationResult::DuplicateLocalName);
    const auto failed = catalog.GetOwnerSnapshot("owner.a");
    assert(failed.HasError());
    assert(failed.firstError ==
        ComponentSchemaRegistrationResult::DuplicateLocalName);
    assert(catalog.Register(Make("owner.a", "other", typeid(short))) ==
        ComponentSchemaRegistrationResult::DuplicateLocalName);
    assert(catalog.GetOwnerSnapshot("owner.a").firstError ==
        ComponentSchemaRegistrationResult::DuplicateLocalName);

    assert(catalog.Register(Make("owner.c", "first", typeid(double))) ==
        ComponentSchemaRegistrationResult::Ok);
    assert(catalog.Register(Make("owner.c", "second", typeid(double))) ==
        ComponentSchemaRegistrationResult::DuplicateType);

    assert(catalog.RemoveOwner("owner.a"));
    assert(!catalog.GetOwnerSnapshot("owner.a").HasError());
    assert(catalog.GetOwnerSnapshot("owner.b").schemas.size() == 1);
    return 0;
}
