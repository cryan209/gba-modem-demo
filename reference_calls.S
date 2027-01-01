.section .romsymbols,"a",%progbits
.balign 4
.global v32bis_caller
v32bis_caller:
.incbin "reference/v32bis-caller.ulaw"
.balign 4
.global v32bis_answerer
v32bis_answerer:
.incbin "reference/v32bis-answerer.ulaw"
.balign 4
.global v34_caller
v34_caller:
.incbin "reference/v34-caller.ulaw"
.balign 4
.global v34_answerer
v34_answerer:
.incbin "reference/v34-answerer.ulaw"
.balign 4
.global v90_caller
v90_caller:
.incbin "reference/v90-caller.ulaw"
.balign 4
.global v90_answerer
v90_answerer:
.incbin "reference/v90-answerer.ulaw"
.balign 4
.global v92_caller
v92_caller:
.incbin "reference/v92-caller.ulaw"
.balign 4
.global v92_answerer
v92_answerer:
.incbin "reference/v92-answerer.ulaw"
.section .note.GNU-stack,"",%progbits
