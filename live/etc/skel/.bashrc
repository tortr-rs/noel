# what every Bash you type in reads
case $- in *i*) ;; *) return;; esac
PS1='\u@\h:\w\$ '
HISTCONTROL=ignoreboth
shopt -s histappend checkwinsize
