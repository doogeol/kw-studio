# KW_PYTHON is a name to look up in PATH, or a path. The commands that use it
# run inside the build tree, so a relative path has to become absolute: for an
# entry of type FILEPATH, CMake does that from the directory it is run in.
set(python_type STRING)
if(KW_PYTHON MATCHES "/")
  set(python_type FILEPATH)
endif()
set(KW_PYTHON python3 CACHE ${python_type}
    "Python that runs scripts/ and the module tests")
if(KW_PYTHON MATCHES "/" AND
   NOT (IS_ABSOLUTE "${KW_PYTHON}" AND EXISTS "${KW_PYTHON}"))
  message(FATAL_ERROR "KW_PYTHON is neither a program name nor the absolute "
                      "path of an existing file: ${KW_PYTHON}")
endif()
