# KW_PYTHON is a name to look up in PATH, or a path. The commands that use it
# run inside the build tree, so a relative path has to become absolute: for an
# entry of type FILEPATH, CMake does that from the directory it is run in.
# KW_PYTHON은 PATH에서 찾을 이름이나 경로다. 이 명령들은 빌드 트리 안에서 실행되므로 상대 경로는 절대 경로로 바꿔야 한다. FILEPATH
# 형식의 항목은 CMake가 실행 디렉터리를 기준으로 변환한다.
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
# The scripts use what older versions do not have, and most of them would run for a while before they fail.
# 스크립트가 예전 버전에 없는 기능을 쓰며 대부분 한동안 실행된 뒤에야 실패한다.
set(KW_PYTHON_NEEDS 3.12)                   # as doc/BUILD.md and scripts/kwcli/doctor.py say
                                            # doc/BUILD.md와 scripts/kwcli/doctor.py의 설명과 같다.
execute_process(COMMAND ${KW_PYTHON} -c "import sys; print('%d.%d.%d' % sys.version_info[:3])"
                RESULT_VARIABLE python_status OUTPUT_VARIABLE python_version ERROR_VARIABLE python_error
                OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT python_status STREQUAL "0")
  message(FATAL_ERROR "KW_PYTHON=${KW_PYTHON} does not run: ${python_status}\n${python_error}\n"
                      "Python ${KW_PYTHON_NEEDS} or later is needed: cmake -DKW_PYTHON=<name or absolute path>")
elseif(python_version VERSION_LESS KW_PYTHON_NEEDS)
  message(FATAL_ERROR "KW_PYTHON=${KW_PYTHON} is Python ${python_version}, "
                      "but Python ${KW_PYTHON_NEEDS} or later is needed: cmake -DKW_PYTHON=<name or absolute path>")
endif()
