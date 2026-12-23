        AREA |.rodata.web|, DATA, READONLY, ALIGN=2
        EXPORT trace_html
        EXPORT trace_html_len
trace_html
        INCBIN ../Web/index.html
trace_html_end
        ALIGN
trace_html_len
        DCD trace_html_end - trace_html
        END
