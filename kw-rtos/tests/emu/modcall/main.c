/* What makes the two files a program module; the test calls their functions itself. */
int main(int argc, char **argv);
int main(int argc, char **argv) { return argc + argv[0][0]; }
