/* 파일의 바이트와 길이만 펌웨어에 넣는다. */
.section .rodata.score,"a"
.balign 4
.global score_file, score_bytes
score_file:
    .incbin "score.kwm"
end_file:
.balign 4
score_bytes:
    .word end_file - score_file
