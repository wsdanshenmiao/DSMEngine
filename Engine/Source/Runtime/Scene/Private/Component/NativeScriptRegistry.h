#pragma once

#include "Component/NativeScript.h"

#include <string_view>

namespace DSM
{
    NativeScriptFactory FindNativeScriptFactory(std::string_view scriptType);
}
