; DESCRIPTION: E93 Hybrid ISO Master Boot Record Source File
; AUTHOR: Erdem Ersoy (eersoy93)
; COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
; LICENSE: Licensed with MIT License. See LICENSE file for details.
;
; The first sector of E93.iso, so that the image also boots when it is
; written to a USB stick or a hard disk as it is (such as Rufus's DD mode).
; A CD boot does not use it.
;
; It does what a BIOS does for an El Torito CD: it reads the boot catalog,
; loads the no emulation boot image (GRUB 0.97's stage2_eltorito) to 7C00h
; and starts it. The boot image reads 2048 byte CD sectors through INT 13h,
; so this code stays in memory and makes a CD drive of the disk: INT 13h
; calls for the drive CD_DRIVE read the disk four 512 byte sectors for
; each CD sector, and the El Torito status call (AX=4B01h) says that the
; drive is a no emulation CD. The other drives are left as they were.
;
; The disk must be read with the INT 13h extensions (AH=42h), which the
; BIOSes that boot from USB have. xorriso writes the partition table.

bits 16
cpu 386
org 0

CD_DRIVE        equ 0E0h        ; The drive number that the boot image gets
LOAD_ADDRESS    equ 7C00h
BDA_MEMORY_KB   equ 413h        ; The KB of conventional memory
BOOT_RECORD     equ 17          ; The CD sector of the El Torito boot record
CODE_SIZE       equ 440         ; The disk signature and the partitions follow

start:
        cli
        xor ax, ax
        mov ss, ax
        mov sp, LOAD_ADDRESS
        mov ds, ax
        sti
        cld

        ; Move to the top KB of conventional memory, which is taken from
        ; the BIOS's count, so that later programs leave it alone
        dec word [BDA_MEMORY_KB]
        mov ax, [BDA_MEMORY_KB]
        shl ax, 6
        mov es, ax
        mov si, LOAD_ADDRESS
        xor di, di
        mov cx, 256
        rep movsw
        xor ax, ax              ; The variables after it start as 0
        mov cl, 16
        rep stosw
        push es
        push word moved
        retf

moved:
        push cs
        pop ds
        mov [boot_drive], dl
        mov word [packet], 16

        mov ah, 41h
        mov bx, 55AAh
        int 13h
        jc fail
        cmp bx, 0AA55h
        jne fail
        test cl, 1
        jz fail

        ; The boot record volume descriptor: type 0, "CD001", and the
        ; sector of the boot catalog at 47h
        mov eax, BOOT_RECORD * 4
        mov cx, 4
        call read_to_load_address
        xor ax, ax
        mov es, ax
        cmp dword [es:LOAD_ADDRESS], 30444300h      ; 0, "CD0"
        jne fail
        mov eax, [es:LOAD_ADDRESS + 47h]
        shl eax, 2
        mov cx, 4
        call read_to_load_address

        ; The validation entry, then the initial entry: bootable (88h), no
        ; emulation (0), the 512 byte sectors to load and their CD sector
        cmp byte [es:LOAD_ADDRESS], 1
        jne fail
        cmp word [es:LOAD_ADDRESS + 32], 0088h
        jne fail
        mov cx, [es:LOAD_ADDRESS + 32 + 6]
        jcxz fail
        mov eax, [es:LOAD_ADDRESS + 32 + 8]
        mov [image_sector], eax
        shl eax, 2
        call read_to_load_address

        ; Hook INT 13h and start the boot image as a BIOS would
        cli
        mov eax, [es:13h * 4]
        mov [old_int13], eax
        mov word [es:13h * 4], int13_hook
        mov [es:13h * 4 + 2], cs
        sti
        mov dl, CD_DRIVE
        jmp 0:LOAD_ADDRESS

; Reads CX sectors of 512 bytes from sector EAX of the disk to 0:7C00h
read_to_load_address:
        mov [packet_count], cx
        mov [packet_sector], eax
        mov dword [packet_buffer], LOAD_ADDRESS
        call read_packet
        jc fail
        ret

; Reads the disk with the packet; CF and AH as INT 13h gives them. When
; the hook is there, it passes the call on, as the drive is not CD_DRIVE.
read_packet:
        mov si, packet
        mov ah, 42h
        mov dl, [boot_drive]
        int 13h
        ret

fail:
        mov si, message
.next:
        cs lodsb
        or al, al
        jz .halt
        mov ah, 0Eh
        mov bx, 7
        int 10h
        jmp .next
.halt:
        hlt
        jmp .halt

; The INT 13h of the CD drive
int13_hook:
        cmp dl, CD_DRIVE
        je .cd_drive
        jmp far [cs:old_int13]

.cd_drive:
        sti
        cmp ah, 42h
        je cd_read
        cmp ah, 41h
        je cd_extensions
        cmp ax, 4B01h
        je cd_status
        cmp ax, 4B00h           ; Terminate emulation: nothing to do
        je success
        cmp ah, 1               ; Reset (0) and status (1)
        jbe success
        mov ah, 1               ; Not supported
        jmp error

; The extensions are there, with the packet calls (CX bit 0)
cd_extensions:
        mov bx, 0AA55h
        mov cx, 1
        mov ah, 30h
        jmp return_ok

; Fills the El Torito specification packet at DS:SI
cd_status:
        mov word [si], 0013h            ; The size, no emulation
        mov word [si + 2], CD_DRIVE     ; The drive, controller 0
        push eax
        mov eax, [cs:image_sector]
        mov [si + 4], eax
        pop eax
        jmp success

; Reads the CD sectors of the packet at DS:SI one at a time
cd_read:
        pushad
        push ds
        mov eax, [si + 8]
        shl eax, 2
        mov ebx, [si + 4]
        mov cx, [si + 2]
        push cs
        pop ds
        mov [packet_sector], eax
        mov [packet_buffer], ebx
.next:
        jcxz .done
        mov word [packet_count], 4
        push cx
        call read_packet
        pop cx
        jc cd_read_error
        add dword [packet_sector], 4
        add word [packet_buffer + 2], 2048 / 16
        dec cx
        jmp .next
.done:
        pop ds
        popad
success:
        xor ah, ah
return_ok:
        push bp
        mov bp, sp
        and byte [bp + 6], 0FEh         ; CF of the caller's flags
        pop bp
        iret

cd_read_error:
        mov [cs:status], ah
        pop ds
        popad
        mov ah, [cs:status]
error:
        push bp
        mov bp, sp
        or byte [bp + 6], 1
        pop bp
        iret

message:        db "E93 boot error", 0

%if $ - $$ > CODE_SIZE
%error "The MBR code is too long"
%endif

        times 510 - ($ - $$) db 0
        dw 0AA55h

; The variables, after the sector in the KB that it is moved to
absolute 512

boot_drive:     resb 1
status:         resb 1
image_sector:   resd 1
old_int13:      resd 1

; The INT 13h extensions packet: its size (16), 0, the sectors to read,
; the buffer (offset, segment) and the 64-bit sector number
packet:         resw 1
packet_count:   resw 1
packet_buffer:  resd 1
packet_sector:  resd 2
