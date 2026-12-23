/* Include exactly the same standalone page used in the desktop tests. */
#if defined(__arm__)
.section .rodata.web,"a",%progbits
#elif defined(_WIN32)
.section .rdata,"dr"
#else
.section .rodata
#endif
.balign 4
.global trace_html
trace_html:
.incbin "Web/index.html"
trace_html_end:
.balign 4
.global trace_html_len
trace_html_len:
#if __SIZEOF_SIZE_T__ == 8
.quad trace_html_end - trace_html
#else
.long trace_html_end - trace_html
#endif
#if !defined(_WIN32) && !defined(__arm__)
.section .note.GNU-stack,"",@progbits
#endif
