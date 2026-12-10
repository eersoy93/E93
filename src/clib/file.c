/* DESCRIPTION: E93 Standard C Library Streams Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "clib.h"

// The streams of stdio.h: stdin, stdout and stderr, and those of fopen(),
// each with the buffer in its struct (or one given to setvbuf()). The
// buffer holds the bytes read and not yet taken, or those written and not
// yet given to the kernel (CLIB_FLAG_WRITING).

static FILE standard_streams[3] =
{
    { .kind = CLIB_FILE_KEYS, .flags = CLIB_FLAG_READ, .mode = _IOLBF, .color = INPUT_COLOR, .pushed = EOF },
    { .kind = CLIB_FILE_CONSOLE, .flags = CLIB_FLAG_WRITE, .mode = _IOLBF, .color = OUTPUT_COLOR, .pushed = EOF },
    { .kind = CLIB_FILE_CONSOLE, .flags = CLIB_FLAG_WRITE, .mode = _IONBF, .color = ERROR_COLOR, .pushed = EOF },
};

static FILE file_streams[FOPEN_MAX];

FILE * const stdin = &standard_streams[0];
FILE * const stdout = &standard_streams[1];
FILE * const stderr = &standard_streams[2];

static void use_own_buffer(FILE * stream)
{
    if (stream->buffer == NULL)
    {
        stream->buffer = stream->own_buffer;
        stream->size = sizeof(stream->own_buffer);
    }
}

static int fail(FILE * stream, int number)
{
    stream->flags |= CLIB_FLAG_ERROR;
    errno = number;
    return EOF;
}

// Gives the bytes to the console or to the file: 0, or EOF after an error
static int write_out(FILE * stream, const unsigned char * bytes, size_t count)
{
    if (stream->kind == CLIB_FILE_CONSOLE)
    {
        e93_write((const char *) bytes, count, stream->color);
        return 0;
    }

    while (count > 0)
    {
        uint32_t written = e93_file_write(stream->handle, bytes, count);

        if (clib_file_result(written))
        {
            stream->flags |= CLIB_FLAG_ERROR;
            return EOF;
        }

        if (written == 0)
        {
            return fail(stream, EIO);
        }

        bytes += written;
        count -= written;
    }

    return 0;
}

int clib_flush(FILE * stream)
{
    if (!(stream->flags & CLIB_FLAG_WRITING))
    {
        return 0;
    }

    size_t count = stream->end;

    stream->flags &= (uint8_t) ~CLIB_FLAG_WRITING;
    stream->start = 0;
    stream->end = 0;
    return (count > 0) ? write_out(stream, stream->buffer, count) : 0;
}

// Drops the bytes read and not taken; the kernel's position of a file goes
// back to the first of them, so that it is where the program read to
static void drop_read(FILE * stream)
{
    int32_t unread = (int32_t) (stream->end - stream->start) + ((stream->pushed != EOF) ? 1 : 0);

    if (!(stream->flags & CLIB_FLAG_WRITING) && stream->kind == CLIB_FILE_DISK && unread > 0)
    {
        e93_seek(stream->handle, -unread, E93_SEEK_CUR);
    }

    if (!(stream->flags & CLIB_FLAG_WRITING))
    {
        stream->start = 0;
        stream->end = 0;
    }

    stream->pushed = EOF;
}

// A line typed on the keyboard, shown as it is typed
static size_t read_line(FILE * stream)
{
    size_t length = 0;

    clib_flush(stdout);

    while (1)
    {
        unsigned char c = (unsigned char) e93_read_char();

        if (c == E93_KEY_BREAK)
        {
            e93_write("^C\n", 3, stream->color);
            stream->flags |= CLIB_FLAG_EOF;
            return 0;
        }

        if (c == E93_KEY_ENTER)
        {
            stream->buffer[length++] = '\n';
            e93_write("\n", 1, stream->color);
            return length;
        }

        if (c == E93_KEY_BACKSPACE)
        {
            if (length > 0)
            {
                length--;
                e93_backspace();
            }
        }
        else if (c >= 0x20 && c != 0x7F && length < stream->size - 1)
        {
            stream->buffer[length++] = c;
            e93_write((const char *) &c, 1, stream->color);
        }
    }
}

// Reads more bytes into the empty buffer: 0, or EOF at the end or after an
// error
static int fill(FILE * stream)
{
    if (stream->flags & (CLIB_FLAG_EOF | CLIB_FLAG_ERROR))
    {
        return EOF;
    }

    if (clib_flush(stream) != 0)
    {
        return EOF;
    }

    use_own_buffer(stream);
    stream->start = 0;
    stream->end = 0;

    if (stream->kind == CLIB_FILE_KEYS)
    {
        stream->end = read_line(stream);
    }
    else
    {
        // Before a program waits for a file of a slow drive, what it wrote
        // to the console is shown
        clib_flush(stdout);

        uint32_t count = e93_read(stream->handle, stream->buffer, stream->size);

        if (clib_file_result(count))
        {
            stream->flags |= CLIB_FLAG_ERROR;
            return EOF;
        }

        if (count == 0)
        {
            stream->flags |= CLIB_FLAG_EOF;
        }

        stream->end = count;
    }

    return (stream->end > 0) ? 0 : EOF;
}

int fgetc(FILE * stream)
{
    if (!(stream->flags & CLIB_FLAG_READ))
    {
        return fail(stream, EBADF);
    }

    if (stream->pushed != EOF)
    {
        int c = stream->pushed;
        stream->pushed = EOF;
        return c;
    }

    if (((stream->flags & CLIB_FLAG_WRITING) || stream->start >= stream->end) && fill(stream) != 0)
    {
        return EOF;
    }

    return stream->buffer[stream->start++];
}

int getc(FILE * stream)
{
    return fgetc(stream);
}

int getchar(void)
{
    return fgetc(stdin);
}

int ungetc(int c, FILE * stream)
{
    if (c == EOF || stream->pushed != EOF || !(stream->flags & CLIB_FLAG_READ))
    {
        return EOF;
    }

    stream->pushed = (unsigned char) c;
    stream->flags &= (uint8_t) ~CLIB_FLAG_EOF;
    return (unsigned char) c;
}

size_t fread(void * buffer, size_t size, size_t count, FILE * stream)
{
    unsigned char * bytes = (unsigned char *) buffer;

    if (size == 0 || count == 0)
    {
        return 0;
    }

    size_t total = size * count;
    size_t done = 0;

    while (done < total)
    {
        if (stream->pushed != EOF || (stream->flags & CLIB_FLAG_WRITING) || stream->start >= stream->end)
        {
            int c = fgetc(stream);

            if (c == EOF)
            {
                break;
            }

            bytes[done++] = (unsigned char) c;
            continue;
        }

        size_t part = stream->end - stream->start;

        if (part > total - done)
        {
            part = total - done;
        }

        memcpy(bytes + done, stream->buffer + stream->start, part);
        stream->start += part;
        done += part;
    }

    return done / size;
}

char * fgets(char * text, int size, FILE * stream)
{
    int length = 0;

    if (size <= 0)
    {
        return NULL;
    }

    while (length < size - 1)
    {
        int c = fgetc(stream);

        if (c == EOF)
        {
            break;
        }

        text[length++] = (char) c;

        if (c == '\n')
        {
            break;
        }
    }

    if (length == 0 || (stream->flags & CLIB_FLAG_ERROR))
    {
        return NULL;
    }

    text[length] = '\0';
    return text;
}

size_t fwrite(const void * buffer, size_t size, size_t count, FILE * stream)
{
    const unsigned char * bytes = (const unsigned char *) buffer;

    if (size == 0 || count == 0)
    {
        return 0;
    }

    if (!(stream->flags & CLIB_FLAG_WRITE))
    {
        fail(stream, EBADF);
        return 0;
    }

    size_t total = size * count;

    if (!(stream->flags & CLIB_FLAG_WRITING))
    {
        drop_read(stream);
        stream->flags |= CLIB_FLAG_WRITING;
        stream->start = 0;
        stream->end = 0;
    }

    if (stream->mode == _IONBF)
    {
        return (write_out(stream, bytes, total) == 0) ? count : 0;
    }

    use_own_buffer(stream);

    for (size_t done = 0; done < total; done++)
    {
        stream->buffer[stream->end++] = bytes[done];

        if (stream->end >= stream->size || (stream->mode == _IOLBF && bytes[done] == '\n'))
        {
            size_t pending = stream->end;

            stream->end = 0;

            if (write_out(stream, stream->buffer, pending) != 0)
            {
                return done / size;
            }
        }
    }

    return count;
}

int fputc(int c, FILE * stream)
{
    unsigned char byte = (unsigned char) c;

    return (fwrite(&byte, 1, 1, stream) == 1) ? byte : EOF;
}

int putc(int c, FILE * stream)
{
    return fputc(c, stream);
}

int putchar(int c)
{
    return fputc(c, stdout);
}

int fputs(const char * text, FILE * stream)
{
    size_t length = strlen(text);

    return (length == 0 || fwrite(text, length, 1, stream) == 1) ? 0 : EOF;
}

int puts(const char * text)
{
    return (fputs(text, stdout) == 0 && fputc('\n', stdout) != EOF) ? 0 : EOF;
}

// The E93_OPEN_ flags of an fopen() mode, or 0 for a wrong one
static uint32_t open_flags(const char * mode)
{
    uint32_t flags;

    switch (mode[0])
    {
        case 'r':
            flags = E93_OPEN_READ;
            break;

        case 'w':
            flags = E93_OPEN_WRITE | E93_OPEN_CREATE | E93_OPEN_TRUNCATE;
            break;

        case 'a':
            flags = E93_OPEN_WRITE | E93_OPEN_CREATE;
            break;

        default:
            return 0;
    }

    for (const char * p = mode + 1; *p != '\0'; p++)
    {
        if (*p == '+')
        {
            flags |= E93_OPEN_READ | E93_OPEN_WRITE;
        }
        else if (*p == 'x' && mode[0] == 'w')
        {
            flags = (flags & ~(uint32_t) (E93_OPEN_CREATE | E93_OPEN_TRUNCATE)) | E93_OPEN_NEW;
        }
        else if (*p != 'b' && *p != 't')
        {
            return 0;
        }
    }

    return flags;
}

// Opens the file into the stream: the stream, or NULL with errno set
static FILE * open_into(FILE * stream, const char * path, const char * mode)
{
    uint32_t flags = open_flags(mode);

    if (flags == 0)
    {
        errno = EINVAL;
        return NULL;
    }

    uint32_t handle = e93_open(path, flags);

    if (clib_file_result(handle))
    {
        return NULL;
    }

    unsigned char * buffer = (stream->buffer != stream->own_buffer) ? stream->buffer : NULL;
    size_t size = stream->size;

    memset(stream, 0, sizeof(*stream));
    stream->kind = CLIB_FILE_DISK;
    stream->flags = (uint8_t) (((flags & E93_OPEN_READ) ? CLIB_FLAG_READ : 0) |
                               ((flags & E93_OPEN_WRITE) ? CLIB_FLAG_WRITE : 0));
    stream->mode = _IOFBF;
    stream->handle = handle;
    stream->pushed = EOF;

    // A buffer given to setvbuf() of a standard stream stays
    if (buffer != NULL)
    {
        stream->buffer = buffer;
        stream->size = size;
    }

    return stream;
}

FILE * fopen(const char * path, const char * mode)
{
    for (int i = 0; i < FOPEN_MAX; i++)
    {
        if (file_streams[i].kind == 0)
        {
            file_streams[i].buffer = NULL;
            return open_into(&file_streams[i], path, mode);
        }
    }

    errno = EMFILE;
    return NULL;
}

// Writes out and closes the stream, which stays in its place
static int close_stream(FILE * stream)
{
    int result = clib_flush(stream);

    if (stream->kind == CLIB_FILE_DISK)
    {
        if (clib_file_result(e93_close(stream->handle)))
        {
            result = EOF;
        }

        if (stream->flags & CLIB_FLAG_TEMP)
        {
            e93_delete(stream->temp_name);
        }
    }

    stream->kind = 0;
    stream->flags = 0;
    return result;
}

FILE * freopen(const char * path, const char * mode, FILE * stream)
{
    close_stream(stream);

    if (path == NULL)
    {
        errno = EINVAL;
        return NULL;
    }

    return open_into(stream, path, mode);
}

int fclose(FILE * stream)
{
    if (stream->kind == 0)
    {
        errno = EBADF;
        return EOF;
    }

    return close_stream(stream);
}

int fflush(FILE * stream)
{
    if (stream != NULL)
    {
        return clib_flush(stream);
    }

    int result = 0;

    for (int i = 0; i < 3; i++)
    {
        result |= clib_flush(&standard_streams[i]);
    }

    for (int i = 0; i < FOPEN_MAX; i++)
    {
        if (file_streams[i].kind != 0)
        {
            result |= clib_flush(&file_streams[i]);
        }
    }

    return result ? EOF : 0;
}

// At the end of the program (e93_exit()): the files are closed, so that
// those of tmpfile() are deleted, and the console gets what it waits for
void e93_clib_flush_all(void)
{
    for (int i = 0; i < FOPEN_MAX; i++)
    {
        if (file_streams[i].kind != 0)
        {
            close_stream(&file_streams[i]);
        }
    }

    for (int i = 0; i < 3; i++)
    {
        if (standard_streams[i].kind == CLIB_FILE_DISK)
        {
            close_stream(&standard_streams[i]);
        }
        else
        {
            clib_flush(&standard_streams[i]);
        }
    }
}

int setvbuf(FILE * stream, char * buffer, int mode, size_t size)
{
    if (mode != _IOFBF && mode != _IOLBF && mode != _IONBF)
    {
        return -1;
    }

    clib_flush(stream);
    stream->mode = (uint8_t) mode;

    if (buffer != NULL && size > 1)
    {
        stream->buffer = (unsigned char *) buffer;
        stream->size = size;
    }

    return 0;
}

void setbuf(FILE * stream, char * buffer)
{
    setvbuf(stream, buffer, (buffer != NULL) ? _IOFBF : _IONBF, BUFSIZ);
}

int fseek(FILE * stream, long offset, int whence)
{
    if (stream->kind != CLIB_FILE_DISK)
    {
        errno = ESPIPE;
        return -1;
    }

    if (clib_flush(stream) != 0)
    {
        return -1;
    }

    drop_read(stream);

    if (clib_file_result(e93_seek(stream->handle, (int32_t) offset, (uint32_t) whence)))
    {
        return -1;
    }

    stream->flags &= (uint8_t) ~CLIB_FLAG_EOF;
    return 0;
}

long ftell(FILE * stream)
{
    if (stream->kind != CLIB_FILE_DISK)
    {
        errno = ESPIPE;
        return -1;
    }

    // What is written goes to the end of the file
    if (stream->flags & CLIB_FLAG_WRITING)
    {
        uint32_t end = e93_seek(stream->handle, 0, E93_SEEK_END);
        return clib_file_result(end) ? -1 : (long) (end + stream->end);
    }

    uint32_t position = e93_seek(stream->handle, 0, E93_SEEK_CUR);

    if (clib_file_result(position))
    {
        return -1;
    }

    return (long) (position - (stream->end - stream->start) - ((stream->pushed != EOF) ? 1 : 0));
}

void rewind(FILE * stream)
{
    fseek(stream, 0, SEEK_SET);
    clearerr(stream);
}

int fgetpos(FILE * stream, fpos_t * position)
{
    long value = ftell(stream);

    if (value < 0)
    {
        return -1;
    }

    *position = value;
    return 0;
}

int fsetpos(FILE * stream, const fpos_t * position)
{
    return fseek(stream, (long) *position, SEEK_SET);
}

int feof(FILE * stream)
{
    return (stream->flags & CLIB_FLAG_EOF) != 0;
}

int ferror(FILE * stream)
{
    return (stream->flags & CLIB_FLAG_ERROR) != 0;
}

void clearerr(FILE * stream)
{
    stream->flags &= (uint8_t) ~(CLIB_FLAG_EOF | CLIB_FLAG_ERROR);
}

void perror(const char * text)
{
    if (text != NULL && *text != '\0')
    {
        fputs(text, stderr);
        fputs(": ", stderr);
    }

    fputs(strerror(errno), stderr);
    fputc('\n', stderr);
}

int remove(const char * path)
{
    uint32_t result = e93_delete(path);

    // remove() takes empty directories too
    if (result == E93_FILE_ERROR_IS_DIRECTORY)
    {
        result = e93_rmdir(path);
    }

    return clib_file_result(result) ? -1 : 0;
}

int rename(const char * source, const char * destination)
{
    return clib_file_result(e93_rename(source, destination)) ? -1 : 0;
}

// TMPnnnnn.TMP in the current directory, a name that is not there yet
char * tmpnam(char * name)
{
    static char own_name[L_tmpnam];
    static unsigned int counter = 0;
    struct e93_dir_entry entry;

    if (name == NULL)
    {
        name = own_name;
    }

    for (unsigned int tries = 0; tries < TMP_MAX; tries++)
    {
        unsigned int number = counter++ % 100000;

        memcpy(name, "TMP00000.TMP", 13);

        for (int digit = 7; digit >= 3; digit--)
        {
            name[digit] = (char) ('0' + number % 10);
            number /= 10;
        }

        if (e93_stat(name, &entry) == E93_FILE_ERROR_NOT_FOUND)
        {
            return name;
        }
    }

    return NULL;
}

// A new file for reading and writing, deleted when it is closed
FILE * tmpfile(void)
{
    char name[L_tmpnam];

    if (tmpnam(name) == NULL)
    {
        errno = EEXIST;
        return NULL;
    }

    FILE * stream = fopen(name, "w+x");

    if (stream != NULL)
    {
        stream->flags |= CLIB_FLAG_TEMP;
        memcpy(stream->temp_name, name, sizeof(name));
    }

    return stream;
}
