#define _GNU_SOURCE
#include <stdio.h>
#include <sys/types.h>
#include <dirent.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>

#define DA_APPEND(array, item) do { \
    array.size++; \
    (array).total_capacity = ((array).size / 256 + 1) * 256; \
    (array).items = reallocarray( \
        (array).items, \
        sizeof(*(array).items), \
        (array).total_capacity \
    ); \
    (array).items[(array).size - 1] = (item); \
} while(0)

typedef struct {
    char *label;
    char *title;
    char *file_path;
    int line_number;
} Todo;

typedef struct {
    Todo *items;
    size_t size;
    size_t total_capacity;
} Todos;

struct {
    char *file_path;
    char *file_type;
} current_file = {0};

Todos todos = {0};
Todo current_todo = {0};

char *read_entire_file(char *file_path) {
    FILE *file = fopen(file_path, "r");
    if (file == NULL) {
        fprintf(stderr, "Sorry, can't read file '%s': %s\n", file_path, strerror(errno));
        exit(EXIT_FAILURE);
    }

    fseek(file, 0, SEEK_END);
    size_t size = ftell(file);
    char *buffer = malloc(size + 1);
    rewind(file);

    fread(buffer, size, 1, file);

    fclose(file);
    buffer[size] = '\0';
    return buffer;
}

bool is_ignored(char *name, char *path) {
    if (name[0] == '.') {
        return true;
    }

    char *cmd;
    // TODO(2026-02-19 01:38:06): make it crossplatform
    // asprintf is a GNU extension, + we don't even check if it returns -1
    // /dev/null is a Unix-only thing
    // and be careful with the command, what if path contains a '?
    // maybe use execl instead?
    // tags: portability, vulnerability, temporary_solution
    asprintf(&cmd, "git check-ignore '%s' >/dev/null 2>&1", path);
    return !system(cmd);;
    free(cmd);
}

bool skip_if_ahead(char **s, char *word) {
    if (!strncmp(*s, word, strlen(word))) {
        *s += strlen(word);
        return true;
    }

    return false;
}

void end_todo() {
    if (!current_todo.title) return;
    DA_APPEND(todos, current_todo);
}

void parse_comment(char *comment, char *file_path, int line_number) {
    if (skip_if_ahead(&comment, "TODO")) {
        end_todo();

        current_todo.file_path = strdup(file_path);
        current_todo.line_number = line_number;

        if (skip_if_ahead(&comment, "(")) {
            char *label_begin = comment;
            size_t label_len = 0;

            while (true) {
                if (*comment == ')') break;
                if (*comment == 0) {
                    // TODO(2026-02-20 11:11:31): show the file and the line of the error
                    printf("Expected `)`\n");
                    return;
                }
                label_len++; comment++;
            }
            comment++;

            current_todo.label = strndup(label_begin, label_len);
        }

        if (!skip_if_ahead(&comment, ":")) {
            // TODO(2026-02-20 11:12:14): show the file and the line of the error
            printf("Expected `:`\n");
            return;
        }

        while (skip_if_ahead(&comment, " "));
        current_todo.title = strdup(comment);

    } else {
        // TODO(2026-02-19 19:08:48): handle comments that start with `deps` and `tags`
        return;
    }
}

void parse_line(char *line, int line_number) {
    if (!strcmp(current_file.file_type, "c")) {
        while (*line != '\0') {
            // TODO(2026-02-22 13:12:57): support block comments
            if (skip_if_ahead(&line, "//")) {
                while (skip_if_ahead(&line, " "));
                parse_comment(line, current_file.file_path, line_number);
            }
            line++;
        }
    }
}

void end_file() {
    end_todo();

    free(current_file.file_path);
    free(current_file.file_type);

    // We're cleaning each memeber individually because current_file = {0} won't work
    current_file.file_path = 0;
    current_file.file_type = 0;
}

void get_todos_in_file(char *name, char* path) {
    char* file_type = NULL;

    for (size_t i = 0; name[i] != 0; i++) {
        if (name[i] == '.') file_type = name + i + 1;
    }

    if (file_type == NULL) return;
    current_file.file_type = strdup(file_type);
    current_file.file_path = path;

    char *file = read_entire_file(path);
    int line_number = 0;

    while (true) {
        int line_len = 0;
        line_number++;

        char *line_begin = file;

        while (*file != '\n' && *file != '\0') {
            file++;
            line_len++;
        }

        char *line = strndup(line_begin, line_len);
        parse_line(line, line_number);
        free(line);

        if (*file) file++;
        else break;
    }

    end_file();
}

void get_todos_in_dir(char *dir_name) {
    DIR *dir;
    struct dirent *entry;

    if ((dir = opendir(dir_name)) != NULL) {
        while ((entry = readdir(dir)) != NULL) {
            char *path;
            asprintf(&path, "%s/%s", dir_name, entry->d_name);
            if (is_ignored(entry->d_name, path)) continue;

            switch (entry->d_type) {
            case DT_REG:
                get_todos_in_file(entry->d_name, path);
                break;

            case DT_DIR:
                get_todos_in_dir(path);
                break;

            default:
                continue;
            }
        }

        closedir(dir);
    }

    else {
        fprintf(stderr, "Failed to open directory '%s': ", dir_name);
        perror("");
        exit(1);
    }
}

int main(int argc, char *argv[]) {
    get_todos_in_dir(".");

    for (size_t i = 0; i < todos.size; i++) {
        printf("%s:%d: %s\n", todos.items[i].file_path,
               todos.items[i].line_number,
               todos.items[i].title);
    }

    return 0;
}
