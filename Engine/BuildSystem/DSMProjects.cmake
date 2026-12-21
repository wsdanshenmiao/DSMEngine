include_guard(GLOBAL)

function(dsm_project_json_get out_var json_text key)
    string(JSON value ERROR_VARIABLE error GET "${json_text}" "${key}")
    if(error)
        set(${out_var} "" PARENT_SCOPE)
    else()
        set(${out_var} "${value}" PARENT_SCOPE)
    endif()
endfunction()

function(dsm_add_manifest_plugin manifest_file output_base)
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
    math(EXPR host_last "${host_count} - 1")
    foreach(host_index RANGE 0 ${host_last})
        string(JSON host_name GET "${manifest_json}" hosts "${host_index}")
        if(host_name STREQUAL "runtime")
            list(APPEND plugin_output_dirs "${output_base}/Plugins/${plugin_folder}")
        elseif(host_name STREQUAL "editor")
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
        "${CMAKE_SOURCE_DIR}/Engine/Source/Public")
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
            -OutputDirectories ${plugin_output_dirs}
            -BuildId development
        VERBATIM)
endfunction()

function(dsm_add_project_from_file project_file)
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
    foreach(forbidden IN ITEMS modules plugins tools tests)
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
            "${CMAKE_SOURCE_DIR}/Engine/Source/Public"
            "${module_source_dir}")
        target_link_libraries(${module_target} PRIVATE DSMEngineRuntime)
        set_target_properties(${module_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${project_binary_dir}"
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/project-import-libs/${module_target}"
            PDB_OUTPUT_DIRECTORY "${project_binary_dir}")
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

    file(GLOB_RECURSE project_plugin_manifests CONFIGURE_DEPENDS
        "${project_root}/Plugins/*.dsmplugin.json")
    string(JSON declared_plugin_count ERROR_VARIABLE declared_plugin_error
        LENGTH "${project_json}" editor plugins)
    if(declared_plugin_error)
        set(declared_plugin_count 0)
    endif()
    if(declared_plugin_count GREATER 0)
        math(EXPR declared_plugin_last "${declared_plugin_count} - 1")
        foreach(declared_index RANGE 0 ${declared_plugin_last})
            string(JSON declared_id GET "${project_json}" editor plugins "${declared_index}" id)
            set(found_manifest "")
            foreach(candidate_manifest IN LISTS project_plugin_manifests)
                file(READ "${candidate_manifest}" candidate_json)
                dsm_project_json_get(candidate_id "${candidate_json}" id)
                if(candidate_id STREQUAL declared_id)
                    if(NOT found_manifest STREQUAL "")
                        message(FATAL_ERROR "项目插件 ID 重复 [${declared_id}]: ${project_root}")
                    endif()
                    set(found_manifest "${candidate_manifest}")
                endif()
            endforeach()
            if(found_manifest STREQUAL "")
                message(FATAL_ERROR
                    "editor.plugins 声明的插件没有源码 manifest [${declared_id}]: ${project_file}")
            endif()
            file(READ "${found_manifest}" found_json)
            string(JSON found_host_count ERROR_VARIABLE found_host_error
                LENGTH "${found_json}" hosts)
            set(has_editor_host FALSE)
            if(NOT found_host_error AND found_host_count GREATER 0)
                math(EXPR found_host_last "${found_host_count} - 1")
                foreach(found_host_index RANGE 0 ${found_host_last})
                    string(JSON found_host GET "${found_json}" hosts "${found_host_index}")
                    if(found_host STREQUAL "editor")
                        set(has_editor_host TRUE)
                    endif()
                endforeach()
            endif()
            if(NOT has_editor_host)
                message(FATAL_ERROR "项目插件必须声明 editor host [${declared_id}]: ${found_manifest}")
            endif()
            dsm_add_manifest_plugin("${found_manifest}" "${project_binary_dir}")
        endforeach()
    endif()
    foreach(candidate_manifest IN LISTS project_plugin_manifests)
        file(READ "${candidate_manifest}" candidate_json)
        dsm_project_json_get(candidate_id "${candidate_json}" id)
        set(is_declared FALSE)
        if(declared_plugin_count GREATER 0)
            math(EXPR declared_plugin_last "${declared_plugin_count} - 1")
            foreach(declared_index RANGE 0 ${declared_plugin_last})
                string(JSON declared_id GET "${project_json}" editor plugins "${declared_index}" id)
                if(candidate_id STREQUAL declared_id)
                    set(is_declared TRUE)
                endif()
            endforeach()
        endif()
        if(NOT is_declared)
            message(FATAL_ERROR
                "项目存在未在 editor.plugins 声明的插件 [${candidate_id}]: ${candidate_manifest}")
        endif()
    endforeach()

    foreach(group IN ITEMS tools tests)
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
                "${CMAKE_SOURCE_DIR}/Engine/Source/Public"
                "${entry_source_dir}")
            target_link_libraries(${entry_target} PRIVATE DSMEngineRuntime)

            if(group STREQUAL "tools")
                set(output_directory
                    "${project_binary_dir}/Tools/${entry_target}")
                set_target_properties(${entry_target} PROPERTIES
                    RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
                    PDB_OUTPUT_DIRECTORY "${output_directory}")
                dsm_stage_target_closure(${entry_target} DSMEngineRuntime)
            else()
                set(output_directory
                    "${CMAKE_SOURCE_DIR}/build/verification/projects/${project_folder}/${entry_target}")
                set_target_properties(${entry_target} PROPERTIES
                    RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
                    PDB_OUTPUT_DIRECTORY "${output_directory}")
                string(JSON tested_count ERROR_VARIABLE tested_error
                    LENGTH "${project_json}" build "${group}" "${entry_index}" testedModules)
                if(NOT tested_error AND tested_count GREATER 0)
                    math(EXPR tested_last "${tested_count} - 1")
                    foreach(tested_index RANGE 0 ${tested_last})
                        string(JSON tested_module GET "${project_json}" build "${group}"
                            "${entry_index}" testedModules "${tested_index}")
                        if(NOT TARGET ${tested_module})
                            message(FATAL_ERROR
                                "项目测试 ${entry_target} 的 testedModules 不存在: ${tested_module}")
                        endif()
                        get_target_property(tested_module_type ${tested_module} DSM_MODULE_TYPE)
                        if(NOT tested_module_type STREQUAL "static")
                            message(FATAL_ERROR
                                "testedModules 只能引用内部静态模块: ${tested_module}")
                        endif()
                        target_link_libraries(${entry_target} PRIVATE ${tested_module})
                        get_target_property(tested_public_includes
                            ${tested_module} DSM_MODULE_PUBLIC_INCLUDES)
                        get_target_property(tested_private_includes
                            ${tested_module} DSM_MODULE_PRIVATE_INCLUDES)
                        if("${tested_public_includes}" STREQUAL "tested_public_includes-NOTFOUND")
                            set(tested_public_includes "")
                        endif()
                        if("${tested_private_includes}" STREQUAL "tested_private_includes-NOTFOUND")
                            set(tested_private_includes "")
                        endif()
                        foreach(include_path IN LISTS tested_public_includes tested_private_includes)
                            target_include_directories(${entry_target} PRIVATE "${include_path}")
                        endforeach()
                    endforeach()
                endif()
                dsm_stage_target_closure(${entry_target} DSMEngineRuntime)
            endif()
        endforeach()
    endforeach()
endfunction()

function(dsm_add_projects_from_manifests)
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
        if(NOT EXISTS "${selected_project_file}")
            message(FATAL_ERROR "项目描述文件不存在: ${selected_project_file}")
        endif()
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
        if(selected_project_file AND
            NOT "${project_file}" STREQUAL "${selected_project_file}")
            continue()
        endif()
        dsm_add_project_from_file("${project_file}")
    endforeach()
endfunction()
