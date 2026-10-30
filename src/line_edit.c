#include "line_edit.h"
#include "jobs.h"
#include "builtin.h"
#include <poll.h>

#define MAX_LINE_LEN 4096
#define MAX_HISTORY_CAP 1000

static struct termios g_orig_termios;
static bool g_raw_mode_enabled = false;

static char *g_history[MAX_HISTORY_CAP];
static int g_history_count = 0;

void line_edit_init(void) {
    g_history_count = 0;
    for (int i = 0; i < MAX_HISTORY_CAP; i++) {
        g_history[i] = NULL;
    }
}

void line_edit_cleanup(void) {
    if (g_raw_mode_enabled) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_termios);
        g_raw_mode_enabled = false;
    }
    for (int i = 0; i < g_history_count; i++) {
        if (g_history[i]) {
            free(g_history[i]);
            g_history[i] = NULL;
        }
    }
    g_history_count = 0;
}

static void enable_raw_mode(void) {
    if (!isatty(STDIN_FILENO)) return;
    if (tcgetattr(STDIN_FILENO, &g_orig_termios) < 0) return;

    struct termios raw = g_orig_termios;
    raw.c_lflag &= ~(ICANON | ECHO | ISIG);
    raw.c_iflag &= ~(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;

    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    g_raw_mode_enabled = true;
}

static void disable_raw_mode(void) {
    if (g_raw_mode_enabled) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_termios);
        g_raw_mode_enabled = false;
    }
}

void history_add(const char *line) {
    if (!line || !*line) return;
    // Don't add duplicate of previous entry
    if (g_history_count > 0 && strcmp(g_history[g_history_count - 1], line) == 0) {
        return;
    }

    if (g_history_count >= MAX_HISTORY_CAP) {
        free(g_history[0]);
        for (int i = 1; i < MAX_HISTORY_CAP; i++) {
            g_history[i - 1] = g_history[i];
        }
        g_history_count = MAX_HISTORY_CAP - 1;
    }

    g_history[g_history_count++] = safe_strdup(line);
}

static void redraw_line(const char *prompt, const char *buf, size_t pos) {
    // Return to start of line, print prompt and buffer, clear remaining line
    printf("\r%s%s\033[K", prompt, buf);
    // Move cursor back to position
    printf("\r%s", prompt);
    if (pos > 0) {
        printf("%.*s", (int)pos, buf);
    }
    fflush(stdout);
}

typedef struct {
    char *name;
    bool is_dir;
} TabMatch;

static int compare_matches(const void *a, const void *b) {
    const TabMatch *ma = (const TabMatch *)a;
    const TabMatch *mb = (const TabMatch *)b;
    return strcmp(ma->name, mb->name);
}

static void handle_tab_completion(const char *prompt, char *buf, size_t *pos, size_t *len) {
    // Find word boundary before cursor
    size_t start = *pos;
    while (start > 0) {
        char c = buf[start - 1];
        if (c == ' ' || c == '\t' || c == '|' || c == '&' ||
            c == ';' || c == '(' || c == ')' || c == '<' || c == '>') {
            break;
        }
        start--;
    }

    size_t prefix_len = *pos - start;
    char prefix[MAX_LINE_LEN];
    memcpy(prefix, buf + start, prefix_len);
    prefix[prefix_len] = '\0';

    char dir_path[MAX_LINE_LEN];
    char file_prefix[MAX_LINE_LEN];
    char *last_slash = strrchr(prefix, '/');

    if (last_slash) {
        size_t dlen = last_slash - prefix + 1;
        memcpy(dir_path, prefix, dlen);
        dir_path[dlen] = '\0';
        strcpy(file_prefix, last_slash + 1);
    } else {
        strcpy(dir_path, ".");
        strcpy(file_prefix, prefix);
    }

    DIR *d = opendir(dir_path);
    if (!d) {
        putchar('\a');
        fflush(stdout);
        return;
    }

    TabMatch matches[512];
    int match_count = 0;
    size_t fprefix_len = strlen(file_prefix);

    struct dirent *entry;
    while ((entry = readdir(d)) != NULL && match_count < 512) {
        // Skip hidden files unless prefix explicitly starts with '.'
        if (entry->d_name[0] == '.' && file_prefix[0] != '.') {
            continue;
        }
        if (strncmp(entry->d_name, file_prefix, fprefix_len) == 0) {
            char full_path[MAX_LINE_LEN * 2];
            if (strcmp(dir_path, ".") == 0) {
                snprintf(full_path, sizeof(full_path), "%s", entry->d_name);
            } else {
                snprintf(full_path, sizeof(full_path), "%s%s", dir_path, entry->d_name);
            }

            struct stat st;
            bool is_dir = false;
            if (stat(full_path, &st) == 0) {
                if (S_ISDIR(st.st_mode)) is_dir = true;
            }

            matches[match_count].name = safe_strdup(entry->d_name);
            matches[match_count].is_dir = is_dir;
            match_count++;
        }
    }
    closedir(d);

    if (match_count == 0) {
        putchar('\a');
        fflush(stdout);
        return;
    }

    qsort(matches, match_count, sizeof(TabMatch), compare_matches);

    if (match_count == 1) {
        // Single match: complete it with trailing slash or space
        char completion[MAX_LINE_LEN];
        if (last_slash) {
            size_t dlen = last_slash - prefix + 1;
            snprintf(completion, sizeof(completion), "%.*s%s%s",
                     (int)dlen, prefix, matches[0].name, matches[0].is_dir ? "/" : " ");
        } else {
            snprintf(completion, sizeof(completion), "%s%s",
                     matches[0].name, matches[0].is_dir ? "/" : " ");
        }

        size_t comp_len = strlen(completion);
        if (*len - prefix_len + comp_len < MAX_LINE_LEN - 1) {
            memmove(buf + start + comp_len, buf + *pos, *len - *pos + 1);
            memcpy(buf + start, completion, comp_len);
            *len = *len - prefix_len + comp_len;
            *pos = start + comp_len;
        }
        redraw_line(prompt, buf, *pos);
    } else {
        // Multiple matches: find longest common prefix
        size_t lcp_len = strlen(matches[0].name);
        for (int i = 1; i < match_count; i++) {
            size_t j = 0;
            while (j < lcp_len && matches[0].name[j] == matches[i].name[j]) {
                j++;
            }
            lcp_len = j;
        }

        if (lcp_len > fprefix_len) {
            // Expand to longest common prefix
            char completion[MAX_LINE_LEN];
            if (last_slash) {
                size_t dlen = last_slash - prefix + 1;
                snprintf(completion, sizeof(completion), "%.*s%.*s",
                         (int)dlen, prefix, (int)lcp_len, matches[0].name);
            } else {
                snprintf(completion, sizeof(completion), "%.*s",
                         (int)lcp_len, matches[0].name);
            }

            size_t comp_len = strlen(completion);
            if (*len - prefix_len + comp_len < MAX_LINE_LEN - 1) {
                memmove(buf + start + comp_len, buf + *pos, *len - *pos + 1);
                memcpy(buf + start, completion, comp_len);
                *len = *len - prefix_len + comp_len;
                *pos = start + comp_len;
            }
            redraw_line(prompt, buf, *pos);
        } else {
            // Already at common prefix: list available completions
            printf("\r\n");
            for (int i = 0; i < match_count; i++) {
                printf("%s%s  ", matches[i].name, matches[i].is_dir ? "/" : "");
            }
            printf("\r\n");
            redraw_line(prompt, buf, *pos);
        }
    }

    for (int i = 0; i < match_count; i++) {
        free(matches[i].name);
    }
}

char *line_edit_read(const char *prompt) {
    if (!isatty(STDIN_FILENO)) {
        char *line = NULL;
        size_t n = 0;
        ssize_t nread = getline(&line, &n, stdin);
        if (nread < 0) {
            if (line) free(line);
            return NULL;
        }
        if (nread > 0 && line[nread - 1] == '\n') {
            line[nread - 1] = '\0';
        }
        return line;
    }

    enable_raw_mode();

    char buf[MAX_LINE_LEN];
    buf[0] = '\0';
    size_t len = 0;
    size_t pos = 0;

    int history_index = g_history_count;
    char *saved_draft = NULL;

    printf("%s", prompt);
    fflush(stdout);

    while (1) {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            disable_raw_mode();
            if (saved_draft) free(saved_draft);
            return NULL;
        }

        if (c == '\r' || c == '\n') {
            printf("\r\n");
            fflush(stdout);
            disable_raw_mode();
            if (saved_draft) free(saved_draft);
            if (len > 0) {
                history_add(buf);
            }
            return safe_strdup(buf);
        }

        if (c == 4) { // Ctrl-D
            if (len == 0) {
                disable_raw_mode();
                if (saved_draft) free(saved_draft);
                return NULL;
            } else if (pos < len) {
                memmove(buf + pos, buf + pos + 1, len - pos);
                len--;
                buf[len] = '\0';
                redraw_line(prompt, buf, pos);
            }
            continue;
        }

        if (c == 3) { // Ctrl-C
            printf("^C\r\n");
            buf[0] = '\0';
            len = 0;
            pos = 0;
            history_index = g_history_count;
            if (saved_draft) {
                free(saved_draft);
                saved_draft = NULL;
            }
            g_last_status = 130;
            printf("%s", prompt);
            fflush(stdout);
            continue;
        }

        if (c == 127 || c == 8) { // Backspace
            if (pos > 0) {
                memmove(buf + pos - 1, buf + pos, len - pos + 1);
                pos--;
                len--;
                redraw_line(prompt, buf, pos);
            }
            continue;
        }

        if (c == '\t') { // Tab key: directory completion
            handle_tab_completion(prompt, buf, &pos, &len);
            continue;
        }

        if (c == 27) { // Escape sequence
            struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
            if (poll(&pfd, 1, 50) > 0) {
                char c2;
                if (read(STDIN_FILENO, &c2, 1) > 0 && c2 == '[') {
                    char c3;
                    if (poll(&pfd, 1, 50) > 0 && read(STDIN_FILENO, &c3, 1) > 0) {
                        if (c3 == 'A') { // UP arrow: history previous
                            if (history_index > 0) {
                                if (history_index == g_history_count) {
                                    if (saved_draft) free(saved_draft);
                                    saved_draft = safe_strdup(buf);
                                }
                                history_index--;
                                strncpy(buf, g_history[history_index], MAX_LINE_LEN - 1);
                                buf[MAX_LINE_LEN - 1] = '\0';
                                len = strlen(buf);
                                pos = len;
                                redraw_line(prompt, buf, pos);
                            }
                        } else if (c3 == 'B') { // DOWN arrow: history next
                            if (history_index < g_history_count) {
                                history_index++;
                                if (history_index == g_history_count) {
                                    if (saved_draft) {
                                        strncpy(buf, saved_draft, MAX_LINE_LEN - 1);
                                        buf[MAX_LINE_LEN - 1] = '\0';
                                    } else {
                                        buf[0] = '\0';
                                    }
                                } else {
                                    strncpy(buf, g_history[history_index], MAX_LINE_LEN - 1);
                                    buf[MAX_LINE_LEN - 1] = '\0';
                                }
                                len = strlen(buf);
                                pos = len;
                                redraw_line(prompt, buf, pos);
                            }
                        } else if (c3 == 'C') { // RIGHT arrow
                            if (pos < len) {
                                pos++;
                                redraw_line(prompt, buf, pos);
                            }
                        } else if (c3 == 'D') { // LEFT arrow
                            if (pos > 0) {
                                pos--;
                                redraw_line(prompt, buf, pos);
                            }
                        } else if (c3 == 'H') { // Home
                            pos = 0;
                            redraw_line(prompt, buf, pos);
                        } else if (c3 == 'F') { // End
                            pos = len;
                            redraw_line(prompt, buf, pos);
                        } else if (c3 >= '0' && c3 <= '9') {
                            char c4;
                            if (poll(&pfd, 1, 50) > 0 && read(STDIN_FILENO, &c4, 1) > 0 && c4 == '~') {
                                if (c3 == '3' && pos < len) { // Delete
                                    memmove(buf + pos, buf + pos + 1, len - pos);
                                    len--;
                                    buf[len] = '\0';
                                    redraw_line(prompt, buf, pos);
                                } else if (c3 == '1' || c3 == '7') { // Home
                                    pos = 0;
                                    redraw_line(prompt, buf, pos);
                                } else if (c3 == '4' || c3 == '8') { // End
                                    pos = len;
                                    redraw_line(prompt, buf, pos);
                                }
                            }
                        }
                    }
                }
            }
            continue;
        }

        // Printable characters
        if ((unsigned char)c >= 32) {
            if (len + 1 < MAX_LINE_LEN) {
                memmove(buf + pos + 1, buf + pos, len - pos + 1);
                buf[pos] = c;
                pos++;
                len++;
                redraw_line(prompt, buf, pos);
            }
        }
    }
}
