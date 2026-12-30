# Sourced by the other scripts: prints the path of nomacs, skipping our own launcher.
find_nomacs() {
    if [ -n "${NOMACS:-}" ]; then
        command -v "$NOMACS"
        return
    fi
    (
        IFS=:
        for dir in $PATH; do
            if [ -f "$dir/nomacs" ] && [ -x "$dir/nomacs" ] && ! head -c 300 "$dir/nomacs" | grep -aq "AI Metadata"; then
                echo "$dir/nomacs"
                exit 0
            fi
        done
        exit 1
    )
}
