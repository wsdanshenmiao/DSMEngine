include_guard(GLOBAL)

function(dsm_begin_engine_module_graph)
    set_property(GLOBAL PROPERTY DSM_ENGINE_MODULE_TARGETS "")
    set_property(GLOBAL PROPERTY DSM_RUNTIME_STATIC_MODULES "")
    set_property(GLOBAL PROPERTY DSM_RUNTIME_OBJECT_TARGETS "")
    set_property(GLOBAL PROPERTY DSM_RUNTIME_EXTRA_OBJECT_TARGETS "")
endfunction()

function(dsm_register_engine_target)
    cmake_parse_arguments(ARG "" "TARGET;ID;TYPE;ROLE;OUTPUT_NAME" "PUBLIC_DEPS;PRIVATE_DEPS;EXTERNAL_SYSTEMS;FEATURES;PUBLIC_INCLUDES;PRIVATE_INCLUDES" ${ARGN})
    if(NOT ARG_TARGET OR NOT ARG_ID OR NOT ARG_TYPE OR NOT ARG_ROLE)
        message(FATAL_ERROR "dsm_register_engine_target 需要 TARGET、ID、TYPE 和 ROLE")
    endif()
    if(NOT TARGET ${ARG_TARGET})
        message(FATAL_ERROR "注册的 CMake target 不存在: ${ARG_TARGET}")
    endif()
    get_target_property(existing_id ${ARG_TARGET} DSM_MODULE_ID)
    if(existing_id)
        message(FATAL_ERROR "CMake target 重复注册模块元数据: ${ARG_TARGET} -> ${ARG_ID}")
    endif()

    set_target_properties(${ARG_TARGET} PROPERTIES
        DSM_MODULE_ID "${ARG_ID}"
        DSM_MODULE_TYPE "${ARG_TYPE}"
        DSM_MODULE_ROLE "${ARG_ROLE}"
        DSM_MODULE_PUBLIC_DEPS "${ARG_PUBLIC_DEPS}"
        DSM_MODULE_PRIVATE_DEPS "${ARG_PRIVATE_DEPS}"
        DSM_MODULE_EXTERNAL_SYSTEMS "${ARG_EXTERNAL_SYSTEMS}"
        DSM_MODULE_FEATURES "${ARG_FEATURES}"
        DSM_MODULE_PUBLIC_INCLUDES "${ARG_PUBLIC_INCLUDES}"
        DSM_MODULE_PRIVATE_INCLUDES "${ARG_PRIVATE_INCLUDES}"
        DSM_MODULE_OUTPUT_NAME "${ARG_ID}")
    if(ARG_OUTPUT_NAME)
        set_target_properties(${ARG_TARGET} PROPERTIES
            DSM_MODULE_OUTPUT_NAME "${ARG_OUTPUT_NAME}"
            OUTPUT_NAME "${ARG_OUTPUT_NAME}")
    endif()

    set_property(GLOBAL APPEND PROPERTY DSM_ENGINE_MODULE_TARGETS ${ARG_TARGET})
endfunction()

function(dsm_add_engine_module)
    cmake_parse_arguments(ARG "" "ID;ROLE" "SOURCES;PUBLIC_DEPS;PRIVATE_DEPS;PUBLIC_INCLUDES;PRIVATE_INCLUDES;DEFINES;PRIVATE_LIBRARIES;EXTERNAL_SYSTEMS;FEATURES;EXTRA_OBJECT_TARGETS" ${ARGN})
    if(NOT ARG_ID OR NOT ARG_ROLE OR NOT ARG_SOURCES)
        message(FATAL_ERROR "dsm_add_engine_module 需要 ID、ROLE 和 SOURCES")
    endif()
    if(TARGET ${ARG_ID})
        message(FATAL_ERROR "Engine 模块 target 重复: ${ARG_ID}")
    endif()

    set(objects_target "${ARG_ID}Objects")
    set(module_public_include "${CMAKE_CURRENT_SOURCE_DIR}/Public")
    set(module_private_include "${CMAKE_CURRENT_SOURCE_DIR}/Private")
    add_library(${objects_target} OBJECT ${ARG_SOURCES})
    target_compile_features(${objects_target} PUBLIC cxx_std_23)
    target_compile_options(${objects_target} PRIVATE /utf-8)
    target_include_directories(${objects_target}
        PUBLIC
            "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
            "${module_public_include}"
            ${ARG_PUBLIC_INCLUDES}
        PRIVATE
            "${module_private_include}"
            "${CMAKE_SOURCE_DIR}/Engine"
            ${ARG_PRIVATE_INCLUDES})
    target_compile_definitions(${objects_target} PRIVATE
        DSMENGINE_EXPORTS
        DSM_RUNTIME_BUILD
        DSM_ENABLE_STREAMLINE=$<BOOL:${DSM_ENABLE_STREAMLINE}>
        ${ARG_DEFINES})
    target_link_libraries(${objects_target}
        PUBLIC
            ${ARG_PUBLIC_DEPS}
        PRIVATE
            EngineEnTT
            EngineJson
            EngineSpdlog
            EngineStbImage
            EngineDDSTextureLoader
            ${ARG_PRIVATE_DEPS}
            ${ARG_PRIVATE_LIBRARIES})

    add_library(${ARG_ID} STATIC $<TARGET_OBJECTS:${objects_target}>)
    target_compile_features(${ARG_ID} PUBLIC cxx_std_23)
    target_include_directories(${ARG_ID}
        PUBLIC
            "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
            "${module_public_include}"
            ${ARG_PUBLIC_INCLUDES}
        PRIVATE
            "${module_private_include}"
            "${CMAKE_SOURCE_DIR}/Engine"
            ${ARG_PRIVATE_INCLUDES})
    target_link_libraries(${ARG_ID}
        PUBLIC
            ${ARG_PUBLIC_DEPS}
        PRIVATE
            EngineEnTT
            EngineJson
            EngineSpdlog
            EngineStbImage
            EngineDDSTextureLoader
            ${ARG_PRIVATE_DEPS}
            ${ARG_PRIVATE_LIBRARIES})
    set_target_properties(${ARG_ID} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
        PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}")

    dsm_register_engine_target(
        TARGET ${ARG_ID}
        ID ${ARG_ID}
        TYPE static
        ROLE ${ARG_ROLE}
        PUBLIC_DEPS ${ARG_PUBLIC_DEPS}
        PRIVATE_DEPS ${ARG_PRIVATE_DEPS}
        EXTERNAL_SYSTEMS ${ARG_EXTERNAL_SYSTEMS}
        FEATURES ${ARG_FEATURES}
        PUBLIC_INCLUDES "${module_public_include}" ${ARG_PUBLIC_INCLUDES}
        PRIVATE_INCLUDES "${module_private_include}" ${ARG_PRIVATE_INCLUDES})

    set_property(GLOBAL APPEND PROPERTY DSM_RUNTIME_STATIC_MODULES ${ARG_ID})
    set_property(GLOBAL APPEND PROPERTY DSM_RUNTIME_OBJECT_TARGETS ${objects_target})
    foreach(extra_target IN LISTS ARG_EXTRA_OBJECT_TARGETS)
        if(NOT TARGET ${extra_target})
            message(FATAL_ERROR "模块 ${ARG_ID} 的额外对象目标不存在: ${extra_target}")
        endif()
        set_property(GLOBAL APPEND PROPERTY DSM_RUNTIME_EXTRA_OBJECT_TARGETS ${extra_target})
    endforeach()
endfunction()

function(dsm_add_runtime_facade target)
    cmake_parse_arguments(ARG "" "" "PRIVATE_LIBRARIES;EXTERNAL_SYSTEMS;FEATURES" ${ARGN})
    if(TARGET ${target})
        message(FATAL_ERROR "Runtime Facade target 重复: ${target}")
    endif()

    get_property(runtime_objects GLOBAL PROPERTY DSM_RUNTIME_OBJECT_TARGETS)
    get_property(extra_objects GLOBAL PROPERTY DSM_RUNTIME_EXTRA_OBJECT_TARGETS)
    get_property(static_modules GLOBAL PROPERTY DSM_RUNTIME_STATIC_MODULES)

    add_library(${target} SHARED)
    foreach(object_target IN LISTS runtime_objects extra_objects)
        target_sources(${target} PRIVATE $<TARGET_OBJECTS:${object_target}>)
    endforeach()
    target_compile_features(${target} PUBLIC cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8)
    target_compile_definitions(${target} PRIVATE DSMENGINE_EXPORTS DSM_RUNTIME_BUILD)
    target_include_directories(${target}
        PUBLIC
            "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
            "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/EngineRuntime/Public"
            "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/boost/pfr/include"
        PRIVATE
            "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/EngineRuntime/Private")
    target_link_libraries(${target}
        PRIVATE
            EngineEnTT
            EngineJson
            EngineSpdlog
            EngineStbImage
            EngineDDSTextureLoader
        PRIVATE
            ${ARG_PRIVATE_LIBRARIES}
            d3d12 dxgi d3dcompiler dxguid
            gdi32 shell32 user32 ole32 comdlg32)
    set_target_properties(${target} PROPERTIES
        WINDOWS_EXPORT_ALL_SYMBOLS FALSE
        RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
        PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}")

    dsm_register_engine_target(
        TARGET ${target}
        ID ${target}
        TYPE shared
        ROLE runtime
        PUBLIC_DEPS DSMRuntime
        PRIVATE_DEPS ${static_modules}
        EXTERNAL_SYSTEMS ${ARG_EXTERNAL_SYSTEMS}
        FEATURES ${ARG_FEATURES})

    if(NOT TARGET DSMEngineProjectSdk)
        set(project_public_includes
            "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts")
        foreach(module_target IN LISTS static_modules)
            get_target_property(module_public_includes
                ${module_target}
                DSM_MODULE_PUBLIC_INCLUDES)
            if(NOT module_public_includes STREQUAL
                "module_public_includes-NOTFOUND")
                list(APPEND project_public_includes ${module_public_includes})
            endif()
        endforeach()
        list(REMOVE_DUPLICATES project_public_includes)

        add_library(DSMEngineProjectSdk INTERFACE)
        target_include_directories(DSMEngineProjectSdk INTERFACE
            ${project_public_includes})
        target_link_libraries(DSMEngineProjectSdk INTERFACE
            ${target}
            EngineEnTT
            EngineBoostPfr)
    endif()

endfunction()

function(dsm_json_array out_var)
    set(result "[")
    set(first TRUE)
    foreach(value IN LISTS ARGN)
        if(NOT first)
            string(APPEND result ", ")
        endif()
        set(first FALSE)
        string(APPEND result "\"${value}\"")
    endforeach()
    string(APPEND result "]")
    set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

function(dsm_finalize_engine_module_graph)
    get_property(targets GLOBAL PROPERTY DSM_ENGINE_MODULE_TARGETS)
    if(NOT targets)
        message(FATAL_ERROR "没有注册任何 Engine 模块 target")
    endif()

    set(known_ids)
    foreach(target IN LISTS targets)
        get_target_property(id ${target} DSM_MODULE_ID)
        get_target_property(type ${target} DSM_MODULE_TYPE)
        get_target_property(role ${target} DSM_MODULE_ROLE)
        get_target_property(public_deps ${target} DSM_MODULE_PUBLIC_DEPS)
        get_target_property(private_deps ${target} DSM_MODULE_PRIVATE_DEPS)
        if("${public_deps}" STREQUAL "public_deps-NOTFOUND")
            set(public_deps "")
        endif()
        if("${private_deps}" STREQUAL "private_deps-NOTFOUND")
            set(private_deps "")
        endif()
        list(APPEND known_ids ${id})
        set("module_type_${id}" "${type}")
        set("module_role_${id}" "${role}")
        foreach(dependency IN LISTS public_deps private_deps)
            if(NOT TARGET ${dependency})
                message(FATAL_ERROR "模块 ${id} 依赖了不存在的 CMake target: ${dependency}")
            endif()
            get_target_property(dep_id ${dependency} DSM_MODULE_ID)
            if(NOT dep_id)
                message(FATAL_ERROR "模块 ${id} 依赖的目标未注册 Engine 模块元数据: ${dependency}")
            endif()
            get_target_property(dep_type ${dependency} DSM_MODULE_TYPE)
            if(type STREQUAL "shared" AND role STREQUAL "runtime" AND id STREQUAL "DSMEngineRuntime")
                continue()
            endif()
            if(NOT type STREQUAL "static" AND dep_type STREQUAL "static")
                message(FATAL_ERROR "产品目标 ${id} 不得直接依赖内部静态模块 ${dep_id}")
            endif()
        endforeach()
    endforeach()

    set(remaining ${known_ids})
    set(resolved)
    while(remaining)
        set(next_remaining)
        set(progress FALSE)
        foreach(id IN LISTS remaining)
            set(target "${id}")
            get_target_property(public_deps ${target} DSM_MODULE_PUBLIC_DEPS)
            get_target_property(private_deps ${target} DSM_MODULE_PRIVATE_DEPS)
            if("${public_deps}" STREQUAL "public_deps-NOTFOUND")
                set(public_deps "")
            endif()
            if("${private_deps}" STREQUAL "private_deps-NOTFOUND")
                set(private_deps "")
            endif()
            set(waiting FALSE)
            foreach(dependency IN LISTS public_deps private_deps)
                get_target_property(dependency_id ${dependency} DSM_MODULE_ID)
                if(dependency_id IN_LIST remaining)
                    set(waiting TRUE)
                    break()
                endif()
            endforeach()
            if(waiting)
                list(APPEND next_remaining ${id})
            else()
                list(APPEND resolved ${id})
                set(progress TRUE)
            endif()
        endforeach()
        if(NOT progress)
            message(FATAL_ERROR "Engine 模块依赖存在循环: ${remaining}")
        endif()
        set(remaining ${next_remaining})
    endwhile()

    set(generated_root "${CMAKE_BINARY_DIR}/generated")
    set(generated_manifest "${generated_root}/dsm_modules.json")
    file(MAKE_DIRECTORY "${generated_root}")

    set(json "{\n  \"schemaVersion\": 1,\n  \"engineModules\": [\n")
    set(first_module TRUE)
    foreach(id IN LISTS resolved)
        get_target_property(type ${id} DSM_MODULE_TYPE)
        get_target_property(role ${id} DSM_MODULE_ROLE)
        get_target_property(public_deps ${id} DSM_MODULE_PUBLIC_DEPS)
        get_target_property(private_deps ${id} DSM_MODULE_PRIVATE_DEPS)
        get_target_property(external_systems ${id} DSM_MODULE_EXTERNAL_SYSTEMS)
        get_target_property(features ${id} DSM_MODULE_FEATURES)
        get_target_property(output_name ${id} DSM_MODULE_OUTPUT_NAME)
        if("${public_deps}" STREQUAL "public_deps-NOTFOUND")
            set(public_deps "")
        endif()
        if("${private_deps}" STREQUAL "private_deps-NOTFOUND")
            set(private_deps "")
        endif()
        if("${external_systems}" STREQUAL "external_systems-NOTFOUND")
            set(external_systems "")
        endif()
        if("${features}" STREQUAL "features-NOTFOUND")
            set(features "")
        endif()
        dsm_json_array(public_json ${public_deps})
        dsm_json_array(private_json ${private_deps})
        dsm_json_array(external_json ${external_systems})
        dsm_json_array(features_json ${features})
        if(NOT first_module)
            string(APPEND json ",\n")
        endif()
        set(first_module FALSE)
        string(APPEND json
            "    {\n"
            "      \"id\": \"${id}\",\n"
            "      \"type\": \"${type}\",\n"
            "      \"role\": \"${role}\",\n"
            "      \"publicDeps\": ${public_json},\n"
            "      \"privateDeps\": ${private_json},\n"
            "      \"externalSystems\": ${external_json},\n"
            "      \"features\": ${features_json},\n"
            "      \"outputName\": \"${output_name}\"\n"
            "    }")
    endforeach()
    string(APPEND json
        "\n  ],\n"
        "  \"externalDeployments\": {\n"
        "    \"DXC\": {\n"
        "      \"version\": \"${DSM_DXC_VERSION}\",\n"
        "      \"files\": [\"dxcompiler.dll\", \"dxil.dll\"]\n"
        "    },\n"
        "    \"Streamline\": {\n"
        "      \"feature\": \"streamline\",\n"
        "      \"source\": \"Engine/Source/ThirdParty/Streamline/bin/x64\",\n"
        "      \"files\": [\n"
        "        \"NvLowLatencyVk.dll\",\n"
        "        \"nvngx_dlss.dll\",\n"
        "        \"sl.common.dll\",\n"
        "        \"sl.dlss.dll\",\n"
        "        \"sl.interposer.dll\",\n"
        "        \"sl.pcl.dll\"\n"
        "      ]\n"
        "    }\n"
        "  }\n"
        "}\n")
    file(WRITE "${generated_manifest}" "${json}")
    set(DSM_GENERATED_MODULES_MANIFEST "${generated_manifest}" PARENT_SCOPE)
endfunction()
