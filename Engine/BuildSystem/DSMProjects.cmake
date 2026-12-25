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

function(dsm_add_manifest_plugin manifest_file output_base)
    set(plugin_project_target "")
    if(ARGC GREATER 2)
        set(plugin_project_target "${ARGV2}")
    endif()
    file(READ "${manifest_file}" manifest_json)
    dsm_project_json_get(plugin_id "${manifest_json}" id)
    dsm_project_json_get(plugin_target "${manifest_json}" buildTarget)
    if(plugin_id STREQUAL "" OR plugin_target STREQUAL "")
        message(FATAL_ERROR "插件源码 manifest 缺少 id/buildTarget: ${manifest_file}")
    endif()
    if(TARGET ${plugin_target})
        message(FATAL_ERROR "插件 target 名称重复: ${plugin_target}")
    endif()

    get_filename_component(plugin_source_dir "${manifest_file}" DIRECTORY)
    get_filename_component(plugin_folder "${plugin_source_dir}" NAME)
    file(GLOB_RECURSE plugin_sources CONFIGURE_DEPENDS "${plugin_source_dir}/*.cpp")
    if(NOT plugin_sources)
        message(FATAL_ERROR "插件没有 .cpp 源码: ${plugin_source_dir}")
    endif()

    string(JSON host_count ERROR_VARIABLE host_error LENGTH "${manifest_json}" hosts)
    if(host_error OR host_count EQUAL 0)
        message(FATAL_ERROR "插件 manifest hosts 无效: ${manifest_file}")
    endif()
    set(plugin_output_dirs)
    set(plugin_for_runtime FALSE)
    set(plugin_for_editor FALSE)
    math(EXPR host_last "${host_count} - 1")
    foreach(host_index RANGE 0 ${host_last})
        string(JSON host_name GET "${manifest_json}" hosts "${host_index}")
        if(host_name STREQUAL "runtime")
            set(plugin_for_runtime TRUE)
            list(APPEND plugin_output_dirs "${output_base}/Plugins/${plugin_folder}")
        elseif(host_name STREQUAL "editor")
            set(plugin_for_editor TRUE)
            list(APPEND plugin_output_dirs "${output_base}/EditorPlugins/${plugin_folder}")
        else()
            message(FATAL_ERROR "插件 manifest 含未知 host [${host_name}]: ${manifest_file}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES plugin_output_dirs)
    list(GET plugin_output_dirs 0 primary_output_dir)

    add_library(${plugin_target} SHARED ${plugin_sources})
    target_compile_features(${plugin_target} PRIVATE cxx_std_23)
    target_compile_options(${plugin_target} PRIVATE /utf-8)
    target_compile_definitions(${plugin_target} PRIVATE DSM_PLUGIN_BUILD)
    target_include_directories(${plugin_target} PRIVATE
        "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts")
    set_target_properties(${plugin_target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${primary_output_dir}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin-import-libs/${plugin_target}"
        PDB_OUTPUT_DIRECTORY "${primary_output_dir}")

    add_custom_command(TARGET ${plugin_target} POST_BUILD
        COMMAND "${DSM_PWSH_EXECUTABLE}"
            -NoLogo
            -NoProfile
            -NonInteractive
            -File "${CMAKE_SOURCE_DIR}/Engine/Tools/StagePluginArtifact.ps1"
            -Target "${plugin_target}"
            -ModulePath "$<TARGET_FILE:${plugin_target}>"
            -SourceManifest "${manifest_file}"
            -OutputDirectories "${plugin_output_dirs}"
            -BuildId development
        VERBATIM)

    if(plugin_for_runtime AND TARGET DSMEngineHost)
        add_dependencies(DSMEngineHost ${plugin_target})
    endif()
    if(plugin_for_editor AND TARGET DSMEditorHost)
        add_dependencies(DSMEditorHost ${plugin_target})
    endif()
    if(plugin_project_target)
        add_dependencies(${plugin_project_target} ${plugin_target})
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
    foreach(forbidden IN ITEMS modules plugins tools)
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
        target_compile_definitions(${module_target} PRIVATE DSM_PROJECT_MODULE_BUILD)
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
        add_custom_command(TARGET ${module_target} POST_BUILD
            COMMAND "${DSM_PWSH_EXECUTABLE}"
                -NoLogo
                -NoProfile
                -NonInteractive
                -File "${CMAKE_SOURCE_DIR}/Engine/Tools/GenerateRuntimeManifest.ps1"
                -ProjectFile "${project_file}"
                -ModulePath "$<TARGET_FILE:${module_target}>"
                -ModuleId "${module_id}"
                -OutputPath "${project_binary_dir}/${project_base}.runtime.json"
                -BuildId development
            VERBATIM)
    endforeach()

    set(runtime_plugin_ids)
    string(JSON runtime_plugin_count ERROR_VARIABLE runtime_plugin_error
        LENGTH "${project_json}" runtime plugins)
    if(NOT runtime_plugin_error AND runtime_plugin_count GREATER 0)
        math(EXPR runtime_plugin_last "${runtime_plugin_count} - 1")
        foreach(runtime_plugin_index RANGE 0 ${runtime_plugin_last})
            string(JSON runtime_plugin_id GET
                "${project_json}" runtime plugins "${runtime_plugin_index}" id)
            if(runtime_plugin_id STREQUAL "")
                message(FATAL_ERROR "runtime.plugins 条目缺少 id: ${project_file}")
            endif()
            list(FIND runtime_plugin_ids "${runtime_plugin_id}" duplicate_index)
            if(NOT duplicate_index EQUAL -1)
                message(FATAL_ERROR "runtime.plugins 声明重复 [${runtime_plugin_id}]: ${project_file}")
            endif()
            list(APPEND runtime_plugin_ids "${runtime_plugin_id}")
        endforeach()
    endif()

    set(editor_plugin_ids)
    string(JSON editor_plugin_count ERROR_VARIABLE editor_plugin_error
        LENGTH "${project_json}" editor plugins)
    if(NOT editor_plugin_error AND editor_plugin_count GREATER 0)
        math(EXPR editor_plugin_last "${editor_plugin_count} - 1")
        foreach(editor_plugin_index RANGE 0 ${editor_plugin_last})
            string(JSON editor_plugin_id GET
                "${project_json}" editor plugins "${editor_plugin_index}" id)
            if(editor_plugin_id STREQUAL "")
                message(FATAL_ERROR "editor.plugins 条目缺少 id: ${project_file}")
            endif()
            list(FIND editor_plugin_ids "${editor_plugin_id}" duplicate_index)
            if(NOT duplicate_index EQUAL -1)
                message(FATAL_ERROR "editor.plugins 声明重复 [${editor_plugin_id}]: ${project_file}")
            endif()
            list(APPEND editor_plugin_ids "${editor_plugin_id}")
        endforeach()
    endif()

    file(GLOB_RECURSE project_plugin_manifests CONFIGURE_DEPENDS
        "${project_root}/Plugins/*.dsmplugin.json")
    set(found_runtime_plugins)
    set(found_editor_plugins)
    set(discovered_plugin_ids)
    foreach(candidate_manifest IN LISTS project_plugin_manifests)
        file(READ "${candidate_manifest}" candidate_json)
        dsm_project_json_get(candidate_id "${candidate_json}" id)
        if(candidate_id STREQUAL "")
            message(FATAL_ERROR "项目插件 manifest 缺少 id: ${candidate_manifest}")
        endif()
        list(FIND discovered_plugin_ids "${candidate_id}" duplicate_index)
        if(NOT duplicate_index EQUAL -1)
            message(FATAL_ERROR "项目插件 ID 重复 [${candidate_id}]: ${project_root}")
        endif()
        list(APPEND discovered_plugin_ids "${candidate_id}")

        string(JSON host_count ERROR_VARIABLE host_error LENGTH "${candidate_json}" hosts)
        if(host_error OR host_count EQUAL 0)
            message(FATAL_ERROR "插件 manifest hosts 无效: ${candidate_manifest}")
        endif()
        set(has_runtime_host FALSE)
        set(has_editor_host FALSE)
        math(EXPR host_last "${host_count} - 1")
        foreach(host_index RANGE 0 ${host_last})
            string(JSON host_name GET "${candidate_json}" hosts "${host_index}")
            if(host_name STREQUAL "runtime")
                set(has_runtime_host TRUE)
            elseif(host_name STREQUAL "editor")
                set(has_editor_host TRUE)
            else()
                message(FATAL_ERROR "插件 manifest 含未知 host [${host_name}]: ${candidate_manifest}")
            endif()
        endforeach()

        list(FIND runtime_plugin_ids "${candidate_id}" runtime_declared_index)
        list(FIND editor_plugin_ids "${candidate_id}" editor_declared_index)
        if(has_runtime_host AND runtime_declared_index EQUAL -1)
            message(FATAL_ERROR
                "项目 Runtime 插件未在 runtime.plugins 声明 [${candidate_id}]: ${candidate_manifest}")
        endif()
        if(has_editor_host AND editor_declared_index EQUAL -1)
            message(FATAL_ERROR
                "项目 Editor 插件未在 editor.plugins 声明 [${candidate_id}]: ${candidate_manifest}")
        endif()
        if(has_runtime_host)
            list(APPEND found_runtime_plugins "${candidate_id}")
        endif()
        if(has_editor_host)
            list(APPEND found_editor_plugins "${candidate_id}")
        endif()
        dsm_add_manifest_plugin(
            "${candidate_manifest}" "${project_binary_dir}" DSMProjectTargets)
    endforeach()

    foreach(runtime_plugin_id IN LISTS runtime_plugin_ids)
        if(NOT runtime_plugin_id IN_LIST found_runtime_plugins)
            message(FATAL_ERROR
                "runtime.plugins 声明的插件没有对应 manifest 或未声明 runtime host [${runtime_plugin_id}]: ${project_file}")
        endif()
    endforeach()
    foreach(editor_plugin_id IN LISTS editor_plugin_ids)
        if(NOT editor_plugin_id IN_LIST found_editor_plugins)
            message(FATAL_ERROR
                "editor.plugins 声明的插件没有对应 manifest 或未声明 editor host [${editor_plugin_id}]: ${project_file}")
        endif()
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
    set(engine_plugin_manifests)
    file(GLOB_RECURSE engine_plugin_manifests CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/Engine/Plugins/*.dsmplugin.json")
    list(SORT engine_plugin_manifests)
    foreach(manifest_file IN LISTS engine_plugin_manifests)
        dsm_add_manifest_plugin("${manifest_file}" "${DSM_ENGINE_BINARIES_DIR}")
    endforeach()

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
