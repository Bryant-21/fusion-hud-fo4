#include "repair/VendorSwitch.h"
#include <cassert>

int main()
{
    using namespace fusionhud;
    const int vendor = 1;
    FUSIONHUD_Provider legacy{};
    legacy.name = "legacy";
    legacy.size = offsetof(FUSIONHUD_Provider, vendorServiceLabel);
    legacy.priority = 100;
    assert(providers::Register(&legacy));
    assert(vendors::Find(&vendor).owner.empty());

    const void* opened{};
    FUSIONHUD_Provider service{};
    service.size = sizeof(service);
    service.name = "example";
    service.user = &opened;
    service.vendorServiceLabel = [](void*, const void*) { return "Switch to service"; };
    service.openVendorService = [](void* user, const void* ref) { *static_cast<const void**>(user) = ref; };
    assert(providers::Register(&service));
    service.name = "preferred";
    service.priority = 10;
    assert(providers::Register(&service));
    assert(vendors::Find(nullptr).owner.empty());
    const auto chosen = vendors::Find(&vendor);
    assert(chosen.owner == "preferred" && chosen.label == "Switch to service");
    assert(vendors::Find(&vendor, "example").owner == "example");
    providers::Unregister("preferred");
    vendors::Open(&vendor, chosen.owner);
    assert(!opened);
    vendors::Open(&vendor, vendors::Find(&vendor).owner);
    assert(opened == &vendor);
    providers::Clear();
}
