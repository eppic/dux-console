# Marks prompts, commands and their output for Dux Console (OSC 133), so it can jump between
# commands and copy the output of the last one. Dux Console starts zsh with this folder as ZDOTDIR:
# the first thing done here is to put your own back, so zsh reads your files as always.
# Off: Settings > Terminal > Shell Integration.

if [[ -n ${DUX_CONSOLE_ZDOTDIR+x} ]]; then
	export ZDOTDIR=$DUX_CONSOLE_ZDOTDIR
	unset DUX_CONSOLE_ZDOTDIR
else
	unset ZDOTDIR
fi

# Before your .zshenv, which may use `return`. The hooks only run once all of your files are loaded.
if [[ -o interactive ]]; then
	_dux_console_precmd() {
		local status_=$?
		emulate -L zsh
		(( ${+_dux_console_started} )) && builtin print -n "\e]133;D;$status_\a"
		typeset -g _dux_console_started=1
		# Behind every other hook, which may set the prompt anew.
		if [[ ${precmd_functions[-1]} != _dux_console_precmd ]]; then
			precmd_functions=(${precmd_functions:#_dux_console_precmd} _dux_console_precmd)
			# The hooks after this one still run and may drop the mark set below.
			builtin print -n '\e]133;A\a'
		fi
		if [[ $PS1 != *'133;A'* ]]; then
			PS1=$'%{\e]133;A\a%}'$PS1$'%{\e]133;B\a%}'
		fi
		if [[ $PS2 != *'133;A'* ]]; then
			PS2=$'%{\e]133;A;k=s\a%}'$PS2$'%{\e]133;B\a%}'
		fi
		# The "%" zsh shows after output without a newline does not belong to the output.
		if [[ $PROMPT_EOL_MARK != *'133;B'* ]]; then
			PROMPT_EOL_MARK=$'%{\e]133;B\a%}'${PROMPT_EOL_MARK-'%B%S%#%s%b'}
		fi
	}
	_dux_console_preexec() {
		# With the command, for notifications; byte by byte in percent encoding.
		emulate -L zsh -o extendedglob -o nomultibyte
		local MATCH MBEGIN MEND
		builtin print -rn -- $'\e]133;C;cmdline_url='${1[1,500]//(#m)[^a-zA-Z0-9]/%${(l:2::0:)$(( [##16] #MATCH & 255 ))}}$'\a'
	}
	typeset -ga precmd_functions preexec_functions
	precmd_functions+=(_dux_console_precmd)
	preexec_functions+=(_dux_console_preexec)
fi

[[ -r ${ZDOTDIR:-$HOME}/.zshenv ]] && . "${ZDOTDIR:-$HOME}/.zshenv"
