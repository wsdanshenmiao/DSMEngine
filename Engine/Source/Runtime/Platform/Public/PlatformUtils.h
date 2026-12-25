#ifndef __PLATFORM_UTILS_H__
#define __PLATFORM_UTILS_H__


#include "PlatformDetection.h"

#include <cstdint>
#include <string>
#include <vector>
#include "DSM/Engine/ModuleExport.h"

namespace DSM::Utility {

    std::wstring UTF8ToWString(const std::string& str);
    std::string WStringToUTF8(const std::wstring& wstr);
    DSM_PLATFORM_API std::string FormatHResult(int32_t result);

    class FileDialogs
    {
    public:
        struct FilterOption
        {
            std::string name;
            std::string pattern;
        };

    public:
        DSM_PLATFORM_API static std::vector<std::string> OpenFile(
            const std::vector<FilterOption>& filters,
            const std::string& title = "Open File");
        DSM_PLATFORM_API static std::vector<std::string> SaveFile(
            const std::vector<FilterOption>& filters,
            const std::string& title = "Save File");

    private:
        static std::vector<std::string> ShowFileDialog(
            bool isOpenDialog,
            const std::vector<FilterOption>& filters,
            const std::string& title = "Save File");

        static std::vector<std::string> ParseMultiSelectFiles(const wchar_t* buffer);
    };
}


#endif
