#!/bin/sh
# Regression tests for the compiled shell. Each case starts a fresh process.
# Compare stdout, the shell exit code and any expected error text separately.
set -eu
export LC_ALL=C
export PATH=/usr/bin:/bin
export MINI_PARENT=from_parent
unset CSE233_UNSET
shell=$(pwd)/minishell
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
cd "$work"
mkdir sub
cp /bin/echo ./localcmd
touch noexec
chmod 600 noexec
count=0

# Input is passed as a printf format argument to %b so that \n and \t
# can be written explicitly, including a final line with no newline.
verify() {
    label=$1
    printf '%b' "$2" > input
    status=0
    timeout 8 "$shell" < input > stdout 2> stderr || status=$?
    sed 's/minishell> //g' stdout > actual
    printf '%b' "$3" > expected
    if [ "$status" != "$4" ] || ! cmp -s actual expected ||
       ! grep -q '^minishell> ' stdout; then
        echo "FAIL $label (exit $status, expected $4)"
        cat input stdout stderr
        diff -u expected actual || :
        exit 1
    fi
    if [ -n "${5:-}" ]; then
        grep -Fq -- "$5" stderr || { echo "Missing diagnostic for $label"; cat stderr; exit 1; }
    elif [ -s stderr ]; then
        echo "Unexpected diagnostic for $label"
        cat stderr
        exit 1
    fi
    count=$((count + 1))
    printf '%02d  PASS  %s\n' "$count" "$label"
}

# Prompt, EOF and command search.
verify 'Empty input and EOF' '' '\n' 0
verify 'Final line without newline' 'echo final' 'final\n\n' 0
verify 'Blank input, tabs and comments' '\n \t \n# comment\necho\tok\nexit\n' 'ok\n' 0
verify 'PATH search and growing argv' 'echo 1 2 3 4 5 6 7 8 9\nexit\n' '1 2 3 4 5 6 7 8 9\n' 0
verify 'Explicit relative path' './localcmd 1 2 3\nexit\n' '1 2 3\n' 0
verify 'Missing program and recovery' 'no_cmd_cse233\necho $?\nexit\n' '127\n' 0 'no_cmd_cse233'
verify 'Existing file without execute permission' './noexec\nexit\n' '' 126 'Permission denied'

# Built-ins and variables. The parent environment is controlled above.
verify 'cd persists in both shell and child' 'cd /tmp\npwd\n/bin/pwd\necho $PWD\nexit\n' '/tmp\n/tmp\n/tmp\n' 0
verify 'Missing directory argument' 'cd\nexit\n' '' 1 'missing directory'
verify 'Invalid directory' 'cd nowhere\nexit\n' '' 1 'nowhere'
verify 'Extra directory argument' 'cd sub sub\nexit\n' '' 1 'too many arguments'
verify 'Explicit exit stops further input' 'exit 7\necho skipped\n' '' 7
verify 'Non-numeric exit' 'exit abc\n' '' 2 'numeric argument required'
verify 'Inherited and undefined variables' 'echo $MINI_PARENT x$CSE233_UNSET.y\nexit\n' 'from_parent x.y\n' 0
verify 'Assignment, expansion and child inheritance' 'A=blue\nB=$A\nprintenv B\nexit\n' 'blue\n' 0
verify 'Empty assignment' 'A=red\nA=\necho [$A]\nexit\n' '[]\n' 0
verify 'Invalid variable name' '9BAD=red\nexit\n' '' 1 'invalid variable name'
verify 'Literal equals and hash in words' 'A=p=q\necho a=b x#y $A # end\nexit\n' 'a=b x#y p=q\n' 0

# Check file contents and restoration of the original standard streams.
verify 'Overwrite, append and read' 'echo old>f\necho first>f\necho second>>f\ncat<f\nexit\n' 'first\nsecond\n' 0
verify 'Append creates a new file' 'echo start >> fresh\ncat fresh\nexit\n' 'start\n' 0
verify 'Missing input and recovery' 'cat < absent\necho $?\necho ok\nexit\n' '1\nok\n' 0 'absent'
verify 'Invalid output target' 'echo fail > sub\nexit\n' '' 1 'Is a directory'
verify 'Built-in output restored' 'pwd > here\necho ok\ncat here\nexit\n' "ok\n$work\n" 0
verify 'Built-in input failure preserves shell' 'pwd < absent\necho next\nexit\n' 'next\n' 0 'absent'
verify 'Variable filename' 'F=name.txt\necho data > $F\ncat < $F\nexit\n' 'data\n' 0

# Data flow, short readers and parser recovery.
verify 'Pipe with both redirections' 'echo first>t\necho second>>t\ncat<t|grep sec>out\ncat out\nexit\n' 'second\n' 0
verify 'Large producer' 'seq 1 90000 | wc -l\nexit\n' '90000\n' 0
verify 'Early reader exit' 'yes | head -n 1\nexit\n' 'y\n' 0
verify 'Pipeline status from right side' 'true | false\necho $?\nexit\n' '1\n' 0
verify 'Pipeline built-in leaves parent unchanged' 'cd sub | cat\npwd\nexit\n' "$work\n" 0
# Each side can finish first. The next command must see both marker files.
cat > mark <<'ENDMARK'
#!/bin/sh
# A delayed side effect makes it possible to check that the parent waited.
sleep 0.15
echo finished > "$1"
ENDMARK
chmod +x mark
verify 'Wait for slower left command' './mark left | true\ncat left\nexit\n' 'finished\n' 0
verify 'Wait for slower right command' 'true | ./mark right\ncat right\nexit\n' 'finished\n' 0
verify 'Missing right command and status' 'true\nls |\necho $?\necho ok\nexit\n' '2\nok\n' 0 'syntax error'
verify 'Missing left command' '| ls\nexit\n' '' 2 'syntax error'
verify 'Missing filename' 'cat <\nexit\n' '' 2 'syntax error'
verify 'Reject a second pipe' 'echo x | cat | cat\nexit\n' '' 2 'syntax error'
verify 'No execution of malformed line' 'echo BAD > wrong |\necho fine\nexit\n' 'fine\n' 0 'syntax error'
test ! -e wrong || { echo "Malformed command created a file"; exit 1; }

# PID values change on every run. Match the start and completion messages.
printf 'cat &\nsleep 0.3\necho ready\nexit\n' > input
timeout 8 "$shell" <input >stdout 2>stderr
pid=$(sed -n 's/.*\[bg \([0-9][0-9]*\)\].*/\1/p' stdout)
test -n "$pid" && grep -Fq "[done $pid]" stdout && grep -q ready stdout &&
    test ! -s stderr || { cat stdout stderr; exit 1; }
count=$((count+1))
printf '%02d  PASS  Background input isolation and reaping\n' "$count"

# A leaked descriptor per iteration would exhaust this deliberately low limit.
(
    ulimit -n 16
    i=0
    while [ "$i" -lt 120 ]; do
        printf 'pwd > here\ncat < here | wc -l > n\n'
        i=$((i+1))
    done > input
    printf 'cat n\nexit\n' >> input
    timeout 15 "$shell" <input >stdout 2>stderr
    test ! -s stderr && grep -q 'minishell> 1$' stdout || { cat stderr; exit 1; }
)
count=$((count+1))
printf '%02d  PASS  120 cycles with a 16-descriptor limit\n' "$count"
printf 'All %d tests passed.\n' "$count"
