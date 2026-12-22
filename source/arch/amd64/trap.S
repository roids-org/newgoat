// The frame is 16-byte aligned on entry (SDM Vol. 3A, 7.14.2), and the pushes
// below keep the FXSAVE area aligned too.
// Interrupts from ring 3 swap in the kernel's GS base, and clear the DF and
// MXCSR the user may have changed.

// The saved CS, past the 15 registers, the vector and the error code.
#define TRAP_FRAME_CS (15 * 8 + 16 + 8)

.section .rodata
.balign 4
trap_mxcsr_default:
    .long 0x1F80

.section .text

.macro TRAP_NOERR num
.global trap_no\num
trap_no\num:
    pushq $0
    pushq $\num

    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    cld
    testb $3, TRAP_FRAME_CS(%rsp)
    jz 1f
    swapgs
1:
    mov %rsp, %rdi
    sub $512, %rsp
    fxsave64 (%rsp)
    ldmxcsr trap_mxcsr_default(%rip)
    call trap
    fxrstor64 (%rsp)
    add $512, %rsp

    testb $3, TRAP_FRAME_CS(%rsp)
    jz 2f
    swapgs
2:

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax

    add $16, %rsp
    iretq
.endm

.macro TRAP_ERR num
.global trap_no\num
trap_no\num:
    pushq $\num

    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    cld
    testb $3, TRAP_FRAME_CS(%rsp)
    jz 1f
    swapgs
1:
    mov %rsp, %rdi
    sub $512, %rsp
    fxsave64 (%rsp)
    ldmxcsr trap_mxcsr_default(%rip)
    call trap
    fxrstor64 (%rsp)
    add $512, %rsp

    testb $3, TRAP_FRAME_CS(%rsp)
    jz 2f
    swapgs
2:

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax

    add $16, %rsp
    iretq
.endm

TRAP_NOERR 0
TRAP_NOERR 1
TRAP_NOERR 2
TRAP_NOERR 3
TRAP_NOERR 4
TRAP_NOERR 5
TRAP_NOERR 6
TRAP_NOERR 7
TRAP_ERR 8
TRAP_NOERR 9
TRAP_ERR 10
TRAP_ERR 11
TRAP_ERR 12
TRAP_ERR 13
TRAP_ERR 14
TRAP_NOERR 15
TRAP_NOERR 16
TRAP_ERR 17
TRAP_NOERR 18
TRAP_NOERR 19
TRAP_NOERR 20
TRAP_ERR 21
TRAP_NOERR 22
TRAP_NOERR 23
TRAP_NOERR 24
TRAP_NOERR 25
TRAP_NOERR 26
TRAP_NOERR 27
TRAP_NOERR 28
TRAP_ERR 29
TRAP_ERR 30
TRAP_NOERR 31
TRAP_NOERR 32
TRAP_NOERR 33
TRAP_NOERR 34
TRAP_NOERR 35
TRAP_NOERR 36
TRAP_NOERR 37
TRAP_NOERR 38
TRAP_NOERR 39
TRAP_NOERR 40
TRAP_NOERR 41
TRAP_NOERR 42
TRAP_NOERR 43
TRAP_NOERR 44
TRAP_NOERR 45
TRAP_NOERR 46
TRAP_NOERR 47
TRAP_NOERR 48
TRAP_NOERR 49
TRAP_NOERR 50
TRAP_NOERR 51
TRAP_NOERR 52
TRAP_NOERR 53
TRAP_NOERR 54
TRAP_NOERR 55
TRAP_NOERR 56
TRAP_NOERR 57
TRAP_NOERR 58
TRAP_NOERR 59
TRAP_NOERR 60
TRAP_NOERR 61
TRAP_NOERR 62
TRAP_NOERR 63
TRAP_NOERR 64
TRAP_NOERR 65
TRAP_NOERR 66
TRAP_NOERR 67
TRAP_NOERR 68
TRAP_NOERR 69
TRAP_NOERR 70
TRAP_NOERR 71
TRAP_NOERR 72
TRAP_NOERR 73
TRAP_NOERR 74
TRAP_NOERR 75
TRAP_NOERR 76
TRAP_NOERR 77
TRAP_NOERR 78
TRAP_NOERR 79
TRAP_NOERR 80
TRAP_NOERR 81
TRAP_NOERR 82
TRAP_NOERR 83
TRAP_NOERR 84
TRAP_NOERR 85
TRAP_NOERR 86
TRAP_NOERR 87
TRAP_NOERR 88
TRAP_NOERR 89
TRAP_NOERR 90
TRAP_NOERR 91
TRAP_NOERR 92
TRAP_NOERR 93
TRAP_NOERR 94
TRAP_NOERR 95
TRAP_NOERR 96
TRAP_NOERR 97
TRAP_NOERR 98
TRAP_NOERR 99
TRAP_NOERR 100
TRAP_NOERR 101
TRAP_NOERR 102
TRAP_NOERR 103
TRAP_NOERR 104
TRAP_NOERR 105
TRAP_NOERR 106
TRAP_NOERR 107
TRAP_NOERR 108
TRAP_NOERR 109
TRAP_NOERR 110
TRAP_NOERR 111
TRAP_NOERR 112
TRAP_NOERR 113
TRAP_NOERR 114
TRAP_NOERR 115
TRAP_NOERR 116
TRAP_NOERR 117
TRAP_NOERR 118
TRAP_NOERR 119
TRAP_NOERR 120
TRAP_NOERR 121
TRAP_NOERR 122
TRAP_NOERR 123
TRAP_NOERR 124
TRAP_NOERR 125
TRAP_NOERR 126
TRAP_NOERR 127
TRAP_NOERR 128
TRAP_NOERR 129
TRAP_NOERR 130
TRAP_NOERR 131
TRAP_NOERR 132
TRAP_NOERR 133
TRAP_NOERR 134
TRAP_NOERR 135
TRAP_NOERR 136
TRAP_NOERR 137
TRAP_NOERR 138
TRAP_NOERR 139
TRAP_NOERR 140
TRAP_NOERR 141
TRAP_NOERR 142
TRAP_NOERR 143
TRAP_NOERR 144
TRAP_NOERR 145
TRAP_NOERR 146
TRAP_NOERR 147
TRAP_NOERR 148
TRAP_NOERR 149
TRAP_NOERR 150
TRAP_NOERR 151
TRAP_NOERR 152
TRAP_NOERR 153
TRAP_NOERR 154
TRAP_NOERR 155
TRAP_NOERR 156
TRAP_NOERR 157
TRAP_NOERR 158
TRAP_NOERR 159
TRAP_NOERR 160
TRAP_NOERR 161
TRAP_NOERR 162
TRAP_NOERR 163
TRAP_NOERR 164
TRAP_NOERR 165
TRAP_NOERR 166
TRAP_NOERR 167
TRAP_NOERR 168
TRAP_NOERR 169
TRAP_NOERR 170
TRAP_NOERR 171
TRAP_NOERR 172
TRAP_NOERR 173
TRAP_NOERR 174
TRAP_NOERR 175
TRAP_NOERR 176
TRAP_NOERR 177
TRAP_NOERR 178
TRAP_NOERR 179
TRAP_NOERR 180
TRAP_NOERR 181
TRAP_NOERR 182
TRAP_NOERR 183
TRAP_NOERR 184
TRAP_NOERR 185
TRAP_NOERR 186
TRAP_NOERR 187
TRAP_NOERR 188
TRAP_NOERR 189
TRAP_NOERR 190
TRAP_NOERR 191
TRAP_NOERR 192
TRAP_NOERR 193
TRAP_NOERR 194
TRAP_NOERR 195
TRAP_NOERR 196
TRAP_NOERR 197
TRAP_NOERR 198
TRAP_NOERR 199
TRAP_NOERR 200
TRAP_NOERR 201
TRAP_NOERR 202
TRAP_NOERR 203
TRAP_NOERR 204
TRAP_NOERR 205
TRAP_NOERR 206
TRAP_NOERR 207
TRAP_NOERR 208
TRAP_NOERR 209
TRAP_NOERR 210
TRAP_NOERR 211
TRAP_NOERR 212
TRAP_NOERR 213
TRAP_NOERR 214
TRAP_NOERR 215
TRAP_NOERR 216
TRAP_NOERR 217
TRAP_NOERR 218
TRAP_NOERR 219
TRAP_NOERR 220
TRAP_NOERR 221
TRAP_NOERR 222
TRAP_NOERR 223
TRAP_NOERR 224
TRAP_NOERR 225
TRAP_NOERR 226
TRAP_NOERR 227
TRAP_NOERR 228
TRAP_NOERR 229
TRAP_NOERR 230
TRAP_NOERR 231
TRAP_NOERR 232
TRAP_NOERR 233
TRAP_NOERR 234
TRAP_NOERR 235
TRAP_NOERR 236
TRAP_NOERR 237
TRAP_NOERR 238
TRAP_NOERR 239
TRAP_NOERR 240
TRAP_NOERR 241
TRAP_NOERR 242
TRAP_NOERR 243
TRAP_NOERR 244
TRAP_NOERR 245
TRAP_NOERR 246
TRAP_NOERR 247
TRAP_NOERR 248
TRAP_NOERR 249
TRAP_NOERR 250
TRAP_NOERR 251
TRAP_NOERR 252
TRAP_NOERR 253
TRAP_NOERR 254
TRAP_NOERR 255

.section .rodata
.global trap_stubs
trap_stubs:
    .quad trap_no0, trap_no1, trap_no2, trap_no3
    .quad trap_no4, trap_no5, trap_no6, trap_no7
    .quad trap_no8, trap_no9, trap_no10, trap_no11
    .quad trap_no12, trap_no13, trap_no14, trap_no15
    .quad trap_no16, trap_no17, trap_no18, trap_no19
    .quad trap_no20, trap_no21, trap_no22, trap_no23
    .quad trap_no24, trap_no25, trap_no26, trap_no27
    .quad trap_no28, trap_no29, trap_no30, trap_no31
    .quad trap_no32, trap_no33, trap_no34, trap_no35
    .quad trap_no36, trap_no37, trap_no38, trap_no39
    .quad trap_no40, trap_no41, trap_no42, trap_no43
    .quad trap_no44, trap_no45, trap_no46, trap_no47
    .quad trap_no48, trap_no49, trap_no50, trap_no51
    .quad trap_no52, trap_no53, trap_no54, trap_no55
    .quad trap_no56, trap_no57, trap_no58, trap_no59
    .quad trap_no60, trap_no61, trap_no62, trap_no63
    .quad trap_no64, trap_no65, trap_no66, trap_no67
    .quad trap_no68, trap_no69, trap_no70, trap_no71
    .quad trap_no72, trap_no73, trap_no74, trap_no75
    .quad trap_no76, trap_no77, trap_no78, trap_no79
    .quad trap_no80, trap_no81, trap_no82, trap_no83
    .quad trap_no84, trap_no85, trap_no86, trap_no87
    .quad trap_no88, trap_no89, trap_no90, trap_no91
    .quad trap_no92, trap_no93, trap_no94, trap_no95
    .quad trap_no96, trap_no97, trap_no98, trap_no99
    .quad trap_no100, trap_no101, trap_no102, trap_no103
    .quad trap_no104, trap_no105, trap_no106, trap_no107
    .quad trap_no108, trap_no109, trap_no110, trap_no111
    .quad trap_no112, trap_no113, trap_no114, trap_no115
    .quad trap_no116, trap_no117, trap_no118, trap_no119
    .quad trap_no120, trap_no121, trap_no122, trap_no123
    .quad trap_no124, trap_no125, trap_no126, trap_no127
    .quad trap_no128, trap_no129, trap_no130, trap_no131
    .quad trap_no132, trap_no133, trap_no134, trap_no135
    .quad trap_no136, trap_no137, trap_no138, trap_no139
    .quad trap_no140, trap_no141, trap_no142, trap_no143
    .quad trap_no144, trap_no145, trap_no146, trap_no147
    .quad trap_no148, trap_no149, trap_no150, trap_no151
    .quad trap_no152, trap_no153, trap_no154, trap_no155
    .quad trap_no156, trap_no157, trap_no158, trap_no159
    .quad trap_no160, trap_no161, trap_no162, trap_no163
    .quad trap_no164, trap_no165, trap_no166, trap_no167
    .quad trap_no168, trap_no169, trap_no170, trap_no171
    .quad trap_no172, trap_no173, trap_no174, trap_no175
    .quad trap_no176, trap_no177, trap_no178, trap_no179
    .quad trap_no180, trap_no181, trap_no182, trap_no183
    .quad trap_no184, trap_no185, trap_no186, trap_no187
    .quad trap_no188, trap_no189, trap_no190, trap_no191
    .quad trap_no192, trap_no193, trap_no194, trap_no195
    .quad trap_no196, trap_no197, trap_no198, trap_no199
    .quad trap_no200, trap_no201, trap_no202, trap_no203
    .quad trap_no204, trap_no205, trap_no206, trap_no207
    .quad trap_no208, trap_no209, trap_no210, trap_no211
    .quad trap_no212, trap_no213, trap_no214, trap_no215
    .quad trap_no216, trap_no217, trap_no218, trap_no219
    .quad trap_no220, trap_no221, trap_no222, trap_no223
    .quad trap_no224, trap_no225, trap_no226, trap_no227
    .quad trap_no228, trap_no229, trap_no230, trap_no231
    .quad trap_no232, trap_no233, trap_no234, trap_no235
    .quad trap_no236, trap_no237, trap_no238, trap_no239
    .quad trap_no240, trap_no241, trap_no242, trap_no243
    .quad trap_no244, trap_no245, trap_no246, trap_no247
    .quad trap_no248, trap_no249, trap_no250, trap_no251
    .quad trap_no252, trap_no253, trap_no254, trap_no255
