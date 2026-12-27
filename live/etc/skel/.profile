# what a login reads. sh reads it too
if [ -n "$BASH" ] && [ -r ~/.bashrc ]; then . ~/.bashrc; fi
