# Marks prompts, commands and their output for Dux Console (OSC 133), so it can jump between
# commands and copy the output of the last one. Dux Console starts bash with this file as its
# --rcfile: it loads your own ~/.bashrc first and changes no file.
# Off: Settings > Terminal > Shell Integration.

[[ -r ~/.bashrc ]] && . ~/.bashrc

# PS0 needs bash 4.4. A prompt that has marks of its own needs none from here.
if [[ $- == *i* && $PS1 != *'133;A'* ]] && ((BASH_VERSINFO[0] * 100 + BASH_VERSINFO[1] >= 404)); then
	# First: the command before this prompt ended.
	__dux_console_ended() {
		local status=$?
		builtin printf '\e]133;D;%s\a' "$status"
		return "$status"
	}

	# Last: programs such as Starship set PS1 anew for every prompt. Of a prompt with several lines,
	# bash redraws only the last one after a resize.
	__dux_console_prompt() {
		local status=$?
		if [[ $PS1 != *'133;A'* ]]; then
			# Its last line says for itself that it is prompt, or it would count as typed text then.
			local last=${PS1##*$'\n'}
			last=${last##*'\n'}
			local above=${PS1%"$last"}
			PS1='\[\e]133;A;redraw=last\a\]'$above${above:+'\[\e]133;P;k=c\a\]'}$last'\[\e]133;B\a\]'
		fi
		[[ $PS2 == *'133;A'* ]] || PS2='\[\e]133;A;k=s\a\]'$PS2'\[\e]133;B\a\]'
		[[ $PS0 == *'133;C'* ]] || PS0=$PS0'\e]133;C\a'
		return "$status"
	}

	if ((BASH_VERSINFO[0] * 100 + BASH_VERSINFO[1] >= 501)); then
		PROMPT_COMMAND=(__dux_console_ended "${PROMPT_COMMAND[@]}" __dux_console_prompt)
	else
		PROMPT_COMMAND=__dux_console_ended$'\n'$PROMPT_COMMAND$'\n'__dux_console_prompt
	fi
fi
