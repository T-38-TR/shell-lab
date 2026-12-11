# mini_shell

A small UNIX shell written in C, contained in a single file (`minishell.c`).
It runs external commands via `fork` + `execvp` and supports the `;`, `|`, `&&`, `||`
operators, I/O redirection, environment variable expansion, and four built-in commands.

An interactive session runs **leak-free and error-free under Valgrind**
(232 allocations / 232 frees, 0 errors). See [Memory Safety](#memory-safety-valgrind).

## Table of Contents
- [Features](#features)
- [Requirements](#requirements)
- [Build & Run](#build--run)
- [Usage](#usage)
- [Syntax](#syntax)
- [How It Works (Architecture)](#how-it-works-architecture)
- [Exit Codes](#exit-codes)
- [Memory Safety (Valgrind)](#memory-safety-valgrind)
- [Scope & Behavior Notes](#scope--behavior-notes)
- [Possible Next Steps](#possible-next-steps)
- [Recent Changes](#recent-changes)
- [Code Notes](#code-notes)
- [Final Note](#final-note)

## Features
- Interactive prompt loop: `mini_shell>: `
- External command execution (`ls`, `grep`, `cat`, `wc`, ... via `execvp` with `PATH` lookup)
- Built-ins: `echo`, `cd`, `pwd`, `exit`
- Command separator: `;`
- Pipelines: `|` - any number of stages, one process per stage
- Logical operators `&&` / `||` with short-circuit evaluation
- Redirection: `>`, `>>`, `<`, `2>`
- Variable expansion: `$VAR`, `$HOME`, `~`
- Table-driven dispatch for both built-ins and redirections (easy to extend)
- `cd` reports failure with a non-zero status, so it composes with `&&` / `||`
- `Ctrl+D` (EOF) exits; `Ctrl+C` does not kill the shell (`SIGINT` is ignored)
- Every allocation is paired with a `free`, including the error/unwind paths

## Requirements
- A POSIX-compatible system (Linux / macOS / WSL)
- A C99-or-newer compiler (GCC / Clang), since `pids[n]` is a VLA
- Optional: Valgrind, to reproduce the memory report below

## Build & Run

```bash
gcc -std=gnu11 -Wall -Wextra -g -o minishell minishell.c
./minishell
```

Strict-standard alternative:

```bash
gcc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -o minishell minishell.c
```

Quit with `exit` or `Ctrl+D`.

## Usage

```bash
mini_shell>: pwd
/home/user

mini_shell>: echo hello world
hello world

mini_shell>: cd /tmp ; pwd
/tmp

mini_shell>: ls -l | grep txt | wc -l
3

mini_shell>: echo $HOME
/home/user

mini_shell>: ls > listing.txt
mini_shell>: cat < listing.txt
mini_shell>: echo extra line >> listing.txt
mini_shell>: nonexistent_command 2> error.txt

mini_shell>: mkdir demo && cd demo
mini_shell>: nonexistent_command || echo something went wrong

mini_shell>: exit
terminating process...
```

## Syntax

### Operators and precedence
Parsing order, lowest precedence first:

| Order | Operator | Description |
|-------|----------|-------------|
| 1 | `;` | Runs commands sequentially; empty segments are skipped |
| 2 | `&&` | Runs the next command if the previous one succeeded (0) |
| 2 | `\|\|` | Runs the next command if the previous one failed (non-zero) |
| 3 | `\|` | Connects the left command's stdout to the right command's stdin |

`|` binds tighter than `&&` / `||`, so `a | b && c | d` is treated as `(a|b) && (c|d)`.

### Redirection

| Operator | Meaning | `open` flags | Mode |
|----------|---------|--------------|------|
| `> file` | stdout, truncate | `O_WRONLY \| O_CREAT \| O_TRUNC` | `0664` |
| `>> file` | stdout, append | `O_WRONLY \| O_CREAT \| O_APPEND` | `0664` |
| `< file` | stdin | `O_RDONLY` | - |
| `2> file` | stderr, truncate | `O_WRONLY \| O_CREAT \| O_TRUNC` | `0644` |

The operator must be a separate word, and one redirection is applied per command:

```bash
echo a > out.txt     # works
echo a >out.txt      # ">out.txt" is treated as a plain argument
```

### Variables
- `$VARNAME` expands to its `getenv` value, or to an empty string if undefined
- `~` expands to `$HOME` (when the argument is exactly `~`)
- Expansion runs before redirection parsing, so `echo $X > $FILE` works

### Built-ins

| Command | Behavior |
|---------|----------|
| `echo [args...]` | Joins arguments with a single space, appends a newline |
| `cd [dir]` | Changes directory; no argument means `$HOME`. Prints `perror("cd")` and returns 1 on failure |
| `pwd` | Prints the working directory (`getcwd`, 1024-byte buffer) |
| `exit [code]` | Prints `terminating process...` and ends the prompt loop |

Anything else is looked up with `execvp`; if it cannot be executed, the status is 127.

## How It Works (Architecture)

```
user input (fgets)
      |
      v
print_progress()        prompt loop, shell_running flag
      |
      v
process_line()          split on ';'
      |
      v
logical_separate()      split '&&' / '||' into command and operator entries
run_logical()           run the chain left to right, short-circuit
      |
      v
run_command()           split on '|'
      |
      +-- one part --> run_single_command()
      |
      +-- many     --> run_pipeline()   (pipe + fork + dup2, N stages)
                              |
                              v
                    arg_parser()        split on spaces/tabs (in place)
                    variables_parser()  $VAR / ~ expansion
                    redirect_parser()   locate operator, remove it from args
                              |
                              v
                    redirect_run()      open + dup2 (table-driven)
                    world_select()      built-in table, else external_command()
                                        (fork + execvp + waitpid)
```

### Key functions
Identifiers are fully English now; earlier names are listed in case you are comparing
with the first revision of the file.

| Function | Earlier name | Role |
|----------|--------------|------|
| `user_input_command` | - | Reads a line, strips the newline, returns `NULL` on EOF |
| `semicolon_separate` | `semicelon_seperate` | Splits on `;` into a `NULL`-terminated `char**` |
| `pipe_separate` | - | Splits on `\|` |
| `logical_separate` | `mantiksal_separate` | Splits commands and `&&` / `\|\|` operators |
| `run_logical` | `mantiksal_calistir` | Walks the chain, short-circuits |
| `process_line` | `satir_isle` | Per-line driver; returns the last status |
| `run_command` | `komut_calistir` | Single command vs. pipeline decision |
| `run_single_command` | `tek_komut_calistir` | Runs directly, or in a child when redirecting |
| `run_pipeline` | `pipe_calistir` | N-stage pipeline; returns the last stage's status |
| `arg_parser` | - | In-place word splitting |
| `variables_parser` | `veriables_parser` | `getenv`-based expansion |
| `redirect_parser` / `redirect_run` | - | Detect / apply redirection |
| `world_select` | - | Built-in lookup (`separator[]`), else `external_command` |
| `external_command` | - | `fork` + `execvp` + `waitpid` |
| `print_progress` | - | Prompt loop |

### System calls used
`fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `open`, `close`, `chdir`, `getcwd`,
`signal`, `_exit`, `getenv`.

## Exit Codes

| Code | Meaning |
|------|---------|
| 0 | Success / empty command |
| 1 | Generic error (`fork` / `pipe` failure, terminated by a signal, invalid redirection, `cd` failure) |
| 127 | `execvp` failed (command not found) |
| other | The external command's own exit code |

In a pipeline the last stage's status is used. `process_line` returns the last command's
status, which the prompt loop currently does not display or store.

## Memory Safety (Valgrind)

An interactive session ending with `exit`:

```
$ valgrind --leak-check=full ./minishell
...
mini_shell>: exit
terminating process...==8440==
==8440==
==8440== HEAP SUMMARY:
==8440==     in use at exit: 0 bytes in 0 blocks
==8440==   total heap usage: 232 allocs, 232 frees, 32,433 bytes allocated
==8440==
==8440== All heap blocks were freed -- no leaks are possible
==8440==
==8440== For lists of detected and suppressed errors, rerun with: -s
==8440== ERROR SUMMARY: 0 errors from 0 contexts (suppressed: 0 from 0)
```

| Metric | Result |
|--------|--------|
| In use at exit | 0 bytes in 0 blocks |
| Allocations / frees | 232 / 232 (balanced) |
| Total allocated | 32,433 bytes |
| Leaks | none possible |
| Errors | 0 from 0 contexts |

What this covers:
- Every splitter (`semicolon_separate`, `pipe_separate`, `logical_separate`) frees its
  parts and the array itself, including the partial-allocation failure paths.
- `arg_parser` returns pointers into the input buffer, so only the pointer array is
  freed. This is intentional design, not a leak.
- Pipeline error paths close the inherited read end and reap already-started children
  before returning.
- `cd` no longer allocates at all (the previous `strdup` of `HOME` was removed), so that
  built-in path is allocation-free.

The numbers above reflect the build at the time of the run. To refresh them:

```bash
printf 'echo hi\nls | wc -l\ncat < minishell.c | wc -l\nexit\n' \
  | valgrind --leak-check=full --show-leak-kinds=all ./minishell
```

Valgrind follows the shell process here; add `--trace-children=yes` if you also want to
inspect the forked stages before they `exec`.

## Scope & Behavior Notes

This is a teaching shell, so the parser and job model are deliberately minimal.
The notes below describe intended simplifications and a few semantics that differ
from bash. The memory report above is clean.

**Parser scope**
- Tokenizing is whitespace and operator based: no quoting or escaping, so `echo "a b"`
  keeps the quote characters, and operators inside quotes are still treated as operators.
- Input is read into a 100-byte buffer (lines up to 99 characters); longer input is
  picked up as the next command. The argument array holds up to 99 entries.
- One redirection per command, with the operator as a standalone word. `2>>`, `&>`,
  `2>&1` and heredocs are out of scope.
- Not implemented: globbing, `$?` / `$$`, command substitution, subshells, background
  `&`, history and line editing.

**Execution semantics worth knowing**
- Pipeline stages call `execvp` directly, so `echo` / `pwd` inside a pipeline resolve to
  the system binaries. `cd` / `exit` in a pipeline, or combined with redirection (which
  also runs in a child), do not affect the shell itself.
- Short-circuiting uses `break`, which ends the whole chain: in a mixed chain such as
  `false && a || b`, `b` is skipped where bash would run it.
- `main` returns 0 regardless of the argument given to `exit N`.
- `SIGINT` is ignored by the shell; `external_command` children restore `SIG_DFL`, while
  pipeline children inherit `SIG_IGN`.

## Possible Next Steps
- A quote-aware tokenizer, with operator splitting layered on top of it
- `getline` for unlimited line length and a dynamically grown argument array
- Multiple redirections per command, plus `2>>` and `2>&1`
- "Skip next command" instead of `break` for mixed `&&` / `||` chains
- Built-in support inside pipelines via `world_select`
- `$?`, `${VAR}`, `cd -` with `OLDPWD`, globbing, background jobs
- readline integration for history and completion
- A small `tests/*.sh` regression script alongside the Valgrind run

## Recent Changes
- Identifiers unified in English: `semicolon_separate` (now matches its prototype),
  `variables_parser`, `separator[]`
- `cd` returns 1 on failure and no longer duplicates `HOME` with `strdup`
- The `exit` message ends with a newline
- `pwd` marks its unused parameter with `(void)args`
- Error messages are English throughout

## Code Notes
- Single file, no dependencies beyond libc and POSIX.
- Memory model: `arg_parser` splits the input buffer in place; argument pointers refer
  into that buffer, so `args` must not be used after the buffer is freed.
- Two table-driven extension points:
  - New built-in: add `{name, function}` to the `separator[]` table in `world_select`
  - New redirection: add an entry to `ops[]` in `redirect_parser` and to
    `redirect_table[]` in `redirect_run`

## Final Note

This project is a learning effort: I set out to build a small Unix shell experience
from scratch in a single file - a prompt, a parser, pipelines, redirection, and basic
process control. It is very much a work in v1 complete with plenty of room to grow
(quoting, jobs, signals, history, and more).

If you spot a bug or have a suggestion, please feel free to open an issue or a pull
request. All feedback is welcome.
