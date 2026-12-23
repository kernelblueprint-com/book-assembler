# Bash completion for linuxbook.
# Install as $(PREFIX)/share/bash-completion/completions/linuxbook or source it.

_linuxbook_commands="config build validate toc index search chapter inspect-symbol inspect-file new-chapter stats version help"
_linuxbook_global_options="--config --help --version -h -V"

_linuxbook_completions()
{
    local cur prev word
    local commands="config build validate toc index search chapter inspect-symbol inspect-file new-chapter stats version help"

    cur=${COMP_WORDS[COMP_CWORD]}
    prev=${COMP_WORDS[COMP_CWORD-1]}

    case "$prev" in
        --config)
            COMPREPLY=($(compgen -f -- "$cur"))
            return 0
            ;;
        inspect-file)
            COMPREPLY=($(compgen -f -- "$cur"))
            return 0
            ;;
    esac

    # Find the first non-option word after the program name: the command.
    local i command=""
    for ((i = 1; i < COMP_CWORD; i++)); do
        word=${COMP_WORDS[i]}
        case "$word" in
            --config)
                ((i++))
                ;;
            --config=*)
                ;;
            -*)
                ;;
            *)
                command=$word
                break
                ;;
        esac
    done

    if [[ -z $command ]]; then
        if [[ $cur == -* ]]; then
            COMPREPLY=($(compgen -W "$_linuxbook_global_options" -- "$cur"))
        else
            COMPREPLY=($(compgen -W "$commands" -- "$cur"))
        fi
        return 0
    fi

    case "$command" in
        help)
            COMPREPLY=($(compgen -W "$commands" -- "$cur"))
            ;;
        search)
            # Free-form query: nothing useful to complete.
            COMPREPLY=()
            ;;
        chapter)
            COMPREPLY=($(compgen -f -- "$cur"))
            ;;
        new-chapter)
            COMPREPLY=($(compgen -W "--category --complexity --prerequisites" -- "$cur"))
            ;;
        inspect-symbol)
            COMPREPLY=()
            ;;
        inspect-file)
            COMPREPLY=($(compgen -f -- "$cur"))
            ;;
        *)
            if [[ $cur == -* ]]; then
                COMPREPLY=($(compgen -W "--config --help" -- "$cur"))
            fi
            ;;
    esac
    return 0
}

complete -F _linuxbook_completions linuxbook
