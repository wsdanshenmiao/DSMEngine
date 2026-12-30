include_guard(GLOBAL)

function(dsm_ensure_project_targets)
    if(NOT TARGET DSMProjectTargets)
        add_custom_target(DSMProjectTargets)
    endif()
endfunction()

function(dsm_project_json_get out_var json_text key)
    string(JSON value ERROR_VARIABLE error GET "${json_text}" "${key}")
    if(error)
        set(${out_var} "" PARENT_SCOPE)
    else()
        set(${out_var} "${value}" PARENT_SCOPE)
    endif()
endfunction()

function(dsm_add_project_from_file project_file)
    dsm_ensure_project_targets()
    file(READ "${project_file}" project_json)
    dsm_project_json_get(project_id "${project_json}" projectId)
    dsm_project_json_get(project_display_name "${project_json}" displayName)
    if(project_id STREQUAL "" OR project_display_name STREQUAL "")
        message(FATAL_ERROR "项目描述缺少 projectId/displayName: ${project_file}")
    endif()
    string(JSON descriptor_schema ERROR_VARIABLE schema_error GET "${project_json}" schemaVersion)
    if(schema_error OR NOT descriptor_schema EQUAL 1)
        message(FATAL_ERROR "项目描述必须使用 schemaVersion=1: ${project_file}")
    endif()
    foreach(forbidden IN ITEMS modules tools)
        string(JSON forbidden_value ERROR_VARIABLE forbidden_lookup_error
            GET "${project_json}" "${forbidden}")
        if(NOT forbidden_lookup_error)
            message(FATAL_ERROR "项目描述顶层不得出现 ${forbidden}: ${project_file}")
        endif()
    endforeach()

    get_filename_component(project_root "${project_file}" DIRECTORY)
    get_filename_component(project_folder "${project_root}" NAME)
    get_filename_component(project_base "${project_file}" NAME_WE)
    set(project_binary_dir
        "${project_root}/Binaries/$<CONFIG>${DSM_RUNTIME_OUTPUT_SUFFIX}")

    string(JSON module_count ERROR_VARIABLE module_error LENGTH "${project_json}" runtime modules)
    if(module_error OR module_count EQUAL 0)
        message(FATAL_ERROR "项目描述 runtime.modules 无效: ${project_file}")
    endif()
    math(EXPR module_last "${module_count} - 1")
    foreach(module_index RANGE 0 ${module_last})
        string(JSON module_id GET "${project_json}" runtime modules "${module_index}" id)
        string(JSON module_target GET "${project_json}" runtime modules "${module_index}" target)
        if(module_id STREQUAL "" OR module_target STREQUAL "")
            message(FATAL_ERROR "runtime.modules 条目缺少 id/target: ${project_file}")
        endif()
        if(TARGET ${module_target})
            message(FATAL_ERROR "项目模块 target 名称重复: ${module_target}")
        endif()

        if(module_count EQUAL 1)
            set(module_source_dir "${project_root}/Source")
            file(GLOB module_sources CONFIGURE_DEPENDS "${module_source_dir}/*.cpp")
        else()
            set(module_source_dir "${project_root}/Source/${module_target}")
            file(GLOB_RECURSE module_sources CONFIGURE_DEPENDS "${module_source_dir}/*.cpp")
        endif()
        if(NOT module_sources)
            message(FATAL_ERROR "项目模块 ${module_target} 没有源码: ${module_source_dir}")
        endif()

        add_library(${module_target} SHARED ${module_sources})
        target_compile_features(${module_target} PRIVATE cxx_std_23)
        target_compile_options(${module_target} PRIVATE /utf-8)
        target_compile_definitions(${module_target} PRIVATE
            DSM_PROJECT_MODULE_BUILD
            DSM_MODULE_ID="${module_id}")
        target_include_directories(${module_target} PRIVATE
            "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
            "${module_source_dir}")
        target_link_libraries(${module_target} PRIVATE DSMEngineProjectSdk)
        set_target_properties(${module_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${project_binary_dir}"
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/project-import-libs/${module_target}"
            PDB_OUTPUT_DIRECTORY "${project_binary_dir}")
        add_dependencies(DSMProjectTargets ${module_target})
        if(TARGET DSMEngineHost)
            add_dependencies(DSMEngineHost ${module_target})
        endif()
        if(TARGET DSMEditorHost)
            add_dependencies(DSMEditorHost ${module_target})
        endif()
        dsm_resolve_host_tool(dsm_host_tool)
        if(TARGET DSMTool)
            add_dependencies(${module_target} DSMTool)
        endif()
        add_custom_command(TARGET ${module_target} POST_BUILD
            COMMAND "${dsm_host_tool}"
                generate-runtime-manifest
                --project-file "${project_file}"
                --module-path "$<TARGET_FILE:${module_target}>"
                --module-id "${module_id}"
                --output-path "${project_binary_dir}/${project_base}.runtime.json"
                --build-id development
            VERBATIM)
    endforeach()

    foreach(group IN ITEMS tools)
        string(JSON entry_count ERROR_VARIABLE group_error
            LENGTH "${project_json}" build "${group}")
        if(group_error OR entry_count EQUAL 0)
            continue()
        endif()
        math(EXPR entry_last "${entry_count} - 1")
        foreach(entry_index RANGE 0 ${entry_last})
            string(JSON entry_id GET "${project_json}" build "${group}" "${entry_index}" id)
            string(JSON entry_target GET "${project_json}" build "${group}" "${entry_index}" target)
            string(JSON entry_source GET "${project_json}" build "${group}" "${entry_index}" source)
            if(entry_id STREQUAL "" OR entry_target STREQUAL "" OR entry_source STREQUAL "")
                message(FATAL_ERROR "build.${group} 条目缺少 id/target/source: ${project_file}")
            endif()
            if(TARGET ${entry_target})
                message(FATAL_ERROR "项目 ${group} target 名称重复: ${entry_target}")
            endif()
            set(entry_source_dir "${project_root}/${entry_source}")
            file(GLOB_RECURSE entry_sources CONFIGURE_DEPENDS "${entry_source_dir}/*.cpp")
            if(NOT entry_sources)
                message(FATAL_ERROR "build.${group}[${entry_id}] 没有 .cpp 源码: ${entry_source_dir}")
            endif()

            add_executable(${entry_target} ${entry_sources})
            target_compile_features(${entry_target} PRIVATE cxx_std_23)
            target_compile_options(${entry_target} PRIVATE /utf-8)
            target_include_directories(${entry_target} PRIVATE
                "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
                "${entry_source_dir}")

            target_link_libraries(${entry_target} PRIVATE DSMEngineProjectSdk)
            set(output_directory
                "${project_binary_dir}/Tools/${entry_target}")
            set_target_properties(${entry_target} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
                PDB_OUTPUT_DIRECTORY "${output_directory}")
            add_dependencies(DSMProjectTargets ${entry_target})
            dsm_stage_target_closure(${entry_target} DSMEngineRuntime)
        endforeach()
    endforeach()
endfunction()

function(dsm_add_projects_from_manifests)
    dsm_ensure_project_targets()

    set(selected_project_file "")
    if(DSM_PROJECT_FILE)
        get_filename_component(selected_project_file "${DSM_PROJECT_FILE}" ABSOLUTE
            BASE_DIR "${CMAKE_SOURCE_DIR}")
        if(NOT EXISTS "${selected_project_file}" OR IS_DIRECTORY "${selected_project_file}")
            message(FATAL_ERROR "项目描述文件不存在或不是文件: ${selected_project_file}")
        endif()
        dsm_add_project_from_file("${selected_project_file}")
        return()
    endif()

    file(GLOB project_dirs LIST_DIRECTORIES true "${CMAKE_SOURCE_DIR}/Projects/*")
    list(SORT project_dirs)
    foreach(project_dir IN LISTS project_dirs)
        if(NOT IS_DIRECTORY "${project_dir}")
            continue()
        endif()
        file(GLOB project_files "${project_dir}/*.dsmproj")
        if(NOT project_files)
            continue()
        endif()
        list(LENGTH project_files project_file_count)
        if(NOT project_file_count EQUAL 1)
            message(FATAL_ERROR "每个项目目录只能有一个 .dsmproj: ${project_dir}")
        endif()
        list(GET project_files 0 project_file)
        dsm_add_project_from_file("${project_file}")
    endforeach()
endfunction()
