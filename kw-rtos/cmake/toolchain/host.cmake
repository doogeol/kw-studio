# The host compiler, as CMake finds it. The file sets nothing; naming it as the toolchain file of board
# "sim" keeps a CMAKE_TOOLCHAIN_FILE from the user's shell from turning the host tests into a cross build.
# CMake가 찾은 호스트 컴파일러를 쓴다. 이 파일은 아무것도 설정하지 않는다. "sim" 보드의 툴체인 파일로 지정해 사용자 셸의
# CMAKE_TOOLCHAIN_FILE이 호스트 테스트를 크로스 빌드로 바꾸지 못하게 한다.
