# Isolated programs (KW_CFG_USERSPACE=1): the gate tables of an image.

# kw_user_gates(<image> <dir> "<groups>" "<module files>" <objects-var>)
#
# Called by kw_image_exports() of an image with KW_CFG_USERSPACE=1. <groups>: the words of EXPORTS, separated by commas;
# <module files>: those of EXPORTS_FOR, or empty: the choice of the export table, so that the gate tables hold no other name.
# Reads the *.gates files beside the sources of the components, drivers and class cores in the image and those of the
# argument GATES of kw_add_image(), and appends the objects of <dir>/gen/kw_gates.c and <dir>/gen/kw_gate_stubs.S to
# <objects-var> (scripts/kwgate.py).
# The same without any chosen name goes into <dir>/bare/ and the property KW_SET_<image>_BARE_GATES, for the image that
# export-report compares with: only the gates that the start code enters are left there.
function(kw_user_gates image dir groups files objects_var)
  foreach(key SOURCES OWN_SOURCES GATES FLAGS INCLUDES)
    get_property(${key} GLOBAL PROPERTY KW_SET_${image}_${key})
  endforeach()
  # Several images may have their sources in one directory: which file belongs to which image is said by GATES.
  if(OWN_SOURCES)
    list(REMOVE_ITEM SOURCES ${OWN_SOURCES})
  endif()
  set(folders)
  foreach(file ${SOURCES})
    get_filename_component(folder ${file} DIRECTORY)
    list(APPEND folders ${folder}/*.gates)
  endforeach()
  list(REMOVE_DUPLICATES folders)
  file(GLOB found CONFIGURE_DEPENDS ${folders})
  list(APPEND GATES ${found})
  list(REMOVE_DUPLICATES GATES)
  set(classes ${KW_ROOT}/dts/bindings ${KW_EXTRA_BINDINGS})
  list(TRANSFORM classes APPEND /classes.json)
  file(GLOB classes ${classes})                        # the generator has checked that there is one

  # The flags of the image, but never LTO: a stub has no body that the optimiser may see, and the linker must see the
  # references of the tables. The warnings for C are none for assembly.
  list(FILTER FLAGS EXCLUDE REGEX "^-flto")
  list(REMOVE_ITEM FLAGS ${KW_C_FLAGS})
  set(scripts ${KW_ROOT}/scripts)
  foreach(part gates bare_gates)
    set(out ${dir}/gen)
    set(choice --groups ${groups})
    if(files)
      list(JOIN files "," for)
      list(APPEND choice --for ${for})
    endif()
    set(all)
    if(part STREQUAL "bare_gates")
      set(out ${dir}/bare)
      set(choice --groups=)
      set(files)
      set(all EXCLUDE_FROM_ALL)
    endif()
    # One command writes exports.json, exports.keys and exports.abi: the first stands for all three.
    add_custom_command(OUTPUT ${out}/kw_gates.c ${out}/kw_gate_stubs.S
      COMMAND ${KW_PYTHON} -B ${scripts}/kwgate.py gen --json ${dir}/exports.json ${choice}
              --keys ${dir}/sdk/exports.keys --abi ${dir}/sdk/exports.abi --classes ${classes} --arch ${KW_ARCH}
              -o ${out} ${GATES}
      DEPENDS ${dir}/exports.json ${files} ${GATES} ${classes}
              ${scripts}/kwgate.py ${scripts}/kwmod.py ${scripts}/kwid.py ${scripts}/kwelf.py
      COMMENT "Gates of ${image}" VERBATIM)
    add_library(${image}.${part} OBJECT ${all} ${out}/kw_gates.c ${out}/kw_gate_stubs.S)
    target_include_directories(${image}.${part} PRIVATE ${INCLUDES})
    target_compile_options(${image}.${part} PRIVATE ${FLAGS} "$<$<COMPILE_LANGUAGE:C>:${KW_C_FLAGS}>")
  endforeach()
  add_dependencies(${image}.gates ${image}.exports)    # its table waits for the same module files
  add_dependencies(${image}.bare_gates ${image}.sdk)
  set_property(GLOBAL PROPERTY KW_SET_${image}_BARE_GATES $<TARGET_OBJECTS:${image}.bare_gates>)
  set(${objects_var} ${${objects_var}} $<TARGET_OBJECTS:${image}.gates> PARENT_SCOPE)
endfunction()
