// abi_check(r, x, y): calls p256_mul_mont with callee-saved registers set to magic values and
// returns the number of callee-saved registers (rbx, rbp, r12-r15, rsp) not preserved, or −1
// if rax ≠ r.
    .intel_syntax noprefix
    .text
    .globl abi_check
    .type abi_check, @function
abi_check:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    sub rsp, 24
    mov [rsp], rdi
    mov [rsp+8], rsp
    movabs rbx, 0x1111111111111111
    movabs rbp, 0x2222222222222222
    movabs r12, 0x3333333333333333
    movabs r13, 0x4444444444444444
    movabs r14, 0x5555555555555555
    movabs r15, 0x6666666666666666
    call p256_mul_mont
    xor ecx, ecx
    movabs rdx, 0x1111111111111111
    cmp rbx, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    movabs rdx, 0x2222222222222222
    cmp rbp, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    movabs rdx, 0x3333333333333333
    cmp r12, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    movabs rdx, 0x4444444444444444
    cmp r13, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    movabs rdx, 0x5555555555555555
    cmp r14, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    movabs rdx, 0x6666666666666666
    cmp r15, rdx
    setne dl
    movzx edx, dl
    add ecx, edx
    cmp rsp, [rsp+8]
    setne dl
    movzx edx, dl
    add ecx, edx
    cmp rax, [rsp]
    mov edx, -1
    cmovne ecx, edx
    mov eax, ecx
    add rsp, 24
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
    .size abi_check, .-abi_check
    .section .note.GNU-stack,"",@progbits
