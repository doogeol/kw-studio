/* What makes the two files a program module; the test calls their functions itself.
 * 두 파일을 하나의 프로그램 모듈로 만든다. 테스트가 각 파일의 함수를 직접 호출한다. */
int main(int argc, char **argv);
int main(int argc, char **argv) { return argc + argv[0][0]; }
