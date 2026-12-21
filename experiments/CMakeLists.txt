set(CACHELAB_EXPERIMENTS "")

# Each experiment is an object library, so its self-registering cases are never dropped by the
# linker. It becomes its own binary, and all of them are linked into the combined `cachelab`.
function(cachelab_experiment dir)
    file(GLOB sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.cpp)
    add_library(exp_${dir} OBJECT ${sources})
    target_compile_definitions(exp_${dir} PRIVATE CACHELAB_EXPERIMENT_NAME="${dir}")
    target_link_libraries(exp_${dir} PUBLIC cachelab::cachelab PRIVATE cachelab_warnings cachelab_kernel_flags)
    add_executable(cachelab_${dir} $<TARGET_OBJECTS:exp_${dir}>)
    target_link_libraries(cachelab_${dir} PRIVATE cachelab_main exp_${dir})
    if(CACHELAB_BUILD_TESTS)
        add_test(NAME experiment.${dir}
            COMMAND cachelab_${dir} --quick --validate --counters none)
    endif()
    set(CACHELAB_EXPERIMENTS ${CACHELAB_EXPERIMENTS} exp_${dir} PARENT_SCOPE)
endfunction()

cachelab_experiment(00_noop)
cachelab_experiment(01_cache_hierarchy)
cachelab_experiment(02_line_alignment)
cachelab_experiment(03_false_sharing)
cachelab_experiment(04_branch_prediction)
cachelab_experiment(05_aos_soa)
cachelab_experiment(06_allocators)
cachelab_experiment(07_simd)

set(all_objects "")
foreach(exp IN LISTS CACHELAB_EXPERIMENTS)
    list(APPEND all_objects $<TARGET_OBJECTS:${exp}>)
endforeach()
add_executable(cachelab_all ${all_objects})
set_target_properties(cachelab_all PROPERTIES OUTPUT_NAME cachelab)
target_link_libraries(cachelab_all PRIVATE cachelab_main ${CACHELAB_EXPERIMENTS})
