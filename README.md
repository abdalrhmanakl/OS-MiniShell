# CSE233 Operating Systems — Assignment 3, Mini Shell

Alamein International University  
Abdalrhman akl  
ID 22100270

## Build and run

Open a Linux terminal in the extracted `minishell` directory. The build uses
GCC, GNU Make 4.3 or later, Flex and GNU Bison. The Makefile uses a grouped
target so parallel builds run Bison once for both the parser and its header.

On Debian or Ubuntu, install any missing build tools with
`sudo apt install build-essential flex bison`. Valgrind is optional.

```sh
make
./minishell
```

At the `minishell>` prompt, try the following commands in an empty working
directory. The first line overwrites `data.txt` if it already exists.

```text
echo first > data.txt
echo second >> data.txt
cat < data.txt | grep sec
cd /tmp
pwd
exit
```

The pipeline prints `second`, and `pwd` prints `/tmp`. Enter `exit` or press
Ctrl-D at an empty prompt to finish. Run `make clean` in the original terminal
to remove generated files, object files and the executable.

## What the shell accepts

- Empty and whitespace-only lines do nothing. Each other line goes through
  Flex and Bison. A syntax error rejects the whole line and returns to the prompt.
- External commands accept arguments. `execvp` searches PATH for a name without
  a slash. A path such as `./prog` is used directly.
- Standalone foreground built-ins run in the shell. `cd dir` changes directory
  and updates PWD. Missing, extra and invalid arguments produce diagnostics.
  `pwd` prints the working directory. `exit` returns the last status.
- The shell inherits its environment. It expands `$VAR` in words, filenames and
  assignment values. Undefined names become empty strings.
- A command can read with `<`, replace a file with `>`, or append with `>>`.
  A foreground built-in temporarily redirects its streams and restores them.
- A single pipe joins two commands. Both run before the parent waits for them.
  The right command sets the foreground pipeline status.

## Additional behavior

- `MSG=hello` and `MSG=` update the environment passed to later programs.
  A literal equals sign in an argument, as in `echo a=b`, stays in that word.
- `$?` expands to the previous status. Examples include 1 for failed file opens,
  2 for syntax errors, 126 for permission denied and 127 for a missing command.
  `exit 7` returns 7 to the launching process.
- `#` at the start of a token begins a comment. `echo a#b` prints `a#b`.
- A trailing `&` starts a command or a two-command pipeline in the background.
  A background command with no input file reads from /dev/null. In a pipeline,
  this applies only to the first command. Completed children are collected before
  the next prompt. Press Enter after `sleep 1 &` finishes to see its completion.

## Limits

Only one pipe is supported. Quotes, escapes, wildcards, tilde expansion, command
substitution, braces around variable names, word splitting and command lists are
outside this grammar. Assignments are standalone and use a single value word.
When a stream is redirected repeatedly, only its last filename is used.
A redirection on a pipe endpoint overrides that connection. Built-ins in
pipelines or background jobs affect only their child. There is no job control,
history, line editor or custom Ctrl-C handler. The prompt also appears in batch mode.

## Verification and files

Run `make test` from this directory. The checks use a POSIX shell and common
Linux tools including GNU coreutils, grep, sed, diff and cmp. Each run works in
a temporary directory. The test target returns a nonzero status on failure.

| File | Role |
| --- | --- |
| shell.l | Flex scanner for words, redirection operators, pipe, background, assignment and newline |
| shell.y | Bison grammar, syntax diagnostics, structure construction and cleanup |
| shell.h | Command and Pipeline data structures |
| main.c | Prompt, input, one parse per line, status and shutdown |
| builtins.c and builtins.h | Directory changes, current directory and exit |
| executor.c and executor.h | Expansion, files, processes, pipes and waiting |
| Makefile | Build, test and clean targets |
| theory_answers.pdf | Questions and answers organized by assignment topic |
| tests/test.sh | Automated checks with expected output and status |
| tests/build_and_test.txt | Tool versions, clean build and test results |
| tests/cases.txt | Commands from the first recorded terminal session |
| tests/run_log.txt | Command output, diagnostics, background completion and Ctrl-D |
| tests/valgrind_log.txt | Memcheck results for the batch input |

To repeat the batch and memory check without overwriting files in the source
directory, run these commands from the project directory in the host shell.
The terminal transcript also includes a second interactive session. Terminal
echo, process IDs and allocation counts may differ from a batch run.

```sh
make
project=$PWD
(
    work=$(mktemp -d) || exit 1
    trap 'rm -rf "$work"' EXIT
    cd "$work" || exit 1
    export LC_ALL=C MINI_PARENT=from_parent
    unset CSE233_UNSET
    cp "$project/minishell" .
    valgrind --leak-check=full --track-fds=yes \
        --show-leak-kinds=definite,indirect,possible \
        --errors-for-leak-kinds=definite,indirect,possible \
        --error-exitcode=92 ./minishell < "$project/tests/cases.txt"
)
```
