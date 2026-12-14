#!/bin/sh
# Sessione grafica DinoLinux Lite, avviata dal login di SLiM.
# GTK_THEME esplicito: le app GTK prendono sempre il tema Dino,
# anche quando non leggono XSETTINGS (es. mousepad).
export GTK_THEME=Dino
exec icewm-session
