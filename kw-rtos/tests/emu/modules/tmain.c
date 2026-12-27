/* A program with a plain main(): nothing of kw-rtos in the source. `unsigned long` is the uint32_t of this compiler.
 * 일반 main()을 쓰는 프로그램이다. 소스에 kw-rtos 코드는 없다. 이 컴파일러의 uint32_t는 unsigned long이다. */
void fw_report(unsigned long v);
static char text[32] = "plain ";
int main(int argc, char **argv)
{
    const char *s = argv[argc - 1];
    unsigned n = 6;
    while ((text[n] = *s++) != 0)
        n++;
    n = 0;
    while (text[n])
        n++;
    fw_report(n);
    return (int)n + argc;
}
