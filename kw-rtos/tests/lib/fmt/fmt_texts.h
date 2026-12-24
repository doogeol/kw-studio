/* Texts and what kw_vfmt() has to make of the format and the arguments behind them. The file that includes this one, inside
 * a function, says with EXPECT_TEXT(want, format, arguments...) what it does with a line; the format is a string literal. */
    EXPECT_TEXT("[3|y|  -42|7    |00ab|z|%]", "[%d|%s|%5d|%-5u|%04x|%c|%%]", 3, "y", -42, 7u, 0xabu, 'z');
    EXPECT_TEXT("", "%s", "");
    EXPECT_TEXT("plain", "plain");
    EXPECT_TEXT("0", "%d", 0);
    EXPECT_TEXT("-1", "%i", -1);
    EXPECT_TEXT("2147483647 -2147483648", "%d %d", INT_MAX, INT_MIN);
    EXPECT_TEXT("4294967295", "%u", UINT_MAX);
    EXPECT_TEXT("0 ffffffff", "%x %x", 0u, UINT_MAX);
    EXPECT_TEXT("deadbeef DEADBEEF", "%x %X", 0xdeadbeefu, 0xdeadbeefu);
    EXPECT_TEXT("9 a f 10 9 A F 10", "%x %x %x %x %X %X %X %X", 9u, 10u, 15u, 16u, 9u, 10u, 15u, 16u);
    /* zeros: the sign first */
    EXPECT_TEXT("-0042", "%05d", -42);
    EXPECT_TEXT("00042", "%05d", 42);
    EXPECT_TEXT("-42", "%03d", -42);
    EXPECT_TEXT("-42", "%02d", -42);
    EXPECT_TEXT("-42", "%0d", -42);
    EXPECT_TEXT("-2147483648", "%011d", INT_MIN);
    EXPECT_TEXT("-02147483648", "%012d", INT_MIN);
    EXPECT_TEXT("0000BEEF", "%08X", 0xbeefu);
    /* width and alignment */
    EXPECT_TEXT("[  -42][-42  ]", "[%5d][%-5d]", -42, -42);
    EXPECT_TEXT("[-42  ][-42  ]", "[%-05d][%0-5d]", -42, -42);
    EXPECT_TEXT("[   ab][ab   ][ab]", "[%5s][%-5s][%1s]", "ab", "ab", "ab");
    EXPECT_TEXT("[   ab]", "[%05s]", "ab");
    EXPECT_TEXT("[  z][z  ][  z]", "[%3c][%-3c][%03c]", 'z', 'z', 'z');
    EXPECT_TEXT("[        42]", "[%10u]", 42u);
    EXPECT_TEXT("[   7][7   ][7   ]", "[%*d][%*d][%-*d]", 4, 7, -4, 7, 4, 7);
    /* precision */
    EXPECT_TEXT("[abc][ab][][]", "[%.3s][%.3s][%.0s][%.s]", "abcdef", "ab", "abc", "abc");
    EXPECT_TEXT("[  abc][abc  ]", "[%5.3s][%-5.3s]", "abcdef", "abcdef");
    EXPECT_TEXT("[ab][abcdef]", "[%.*s][%.*s]", 2, "abcdef", -1, "abcdef");
    EXPECT_TEXT("[    ab]", "[%*.*s]", 6, 2, "abcdef");
    EXPECT_TEXT("abc", "%.3s", (const char *)(const char[3]){ 'a', 'b', 'c' });      /* no NUL */
    EXPECT_TEXT("[(null)][(nu]", "[%s][%.3s]", (const char *)NULL, (const char *)NULL);
    EXPECT_TEXT("[   42]", "[%5.3d]", 42);                      /* no meaning for a number here */
    /* lengths, pointer */
    EXPECT_TEXT("-5 6 7 8 9", "%ld %lu %zu %hu %hhu", (long)-5, 6ul, (size_t)7, 8u, 9u);
    EXPECT_TEXT("0000beef", "%p", (void *)0xbeef);
    EXPECT_TEXT("00000000 12345678", "%p %-12p", NULL, (void *)0x12345678);
    EXPECT_TEXT("100%", "%d%%", 100);
