; SPDX-License-Identifier: AGPL-3.0-only
;
; The texts of the setup program. It uses the language of Windows, or English
; if the characters of Windows cannot show the language.

; Define all texts in one language. A missing text stops the build.
!macro language NAME PROGRAM DLLS PRINTERS FILETYPE STARTMENU DESKTOP PROGRAMMING POLICIES PROFILE IN_USE OPTION KEEPS
  !insertmacro MUI_LANGUAGE "${NAME}"
  LangString NAME_PROGRAM ${LANG_${NAME}} "${PROGRAM}"
  LangString NAME_DLLS ${LANG_${NAME}} "${DLLS}"
  LangString NAME_PRINTERS ${LANG_${NAME}} "${PRINTERS}"
  LangString NAME_FILETYPE ${LANG_${NAME}} "${FILETYPE}"
  LangString NAME_STARTMENU ${LANG_${NAME}} "${STARTMENU}"
  LangString NAME_DESKTOP ${LANG_${NAME}} "${DESKTOP}"
  LangString NAME_PROGRAMMING ${LANG_${NAME}} "${PROGRAMMING}"
  LangString NAME_POLICIES ${LANG_${NAME}} "${POLICIES}"
  LangString TEXT_PROFILE ${LANG_${NAME}} "${PROFILE}"
  LangString TEXT_IN_USE ${LANG_${NAME}} "${IN_USE}"
  LangString TEXT_OPTION ${LANG_${NAME}} "${OPTION}"
  LangString TEXT_KEEPS ${LANG_${NAME}} "${KEEPS}"
!macroend

!insertmacro language English \
  "OpenPCOMM (necessary)" \
  "DLLs for other programs" \
  "Printer definition files" \
  "Open .ws profiles with OpenPCOMM" \
  "Shortcut in the Start menu" \
  "Shortcut on the desktop" \
  "Files for programmers" \
  "Group Policy templates for administrators" \
  "OpenPCOMM profile" \
  "A program uses this file. Close OpenPCOMM and the programs that control it, then select Retry." \
  "This option is not correct:" \
  "This removes OpenPCOMM from your computer. Your profiles and settings stay."

!insertmacro language German \
  "OpenPCOMM (erforderlich)" \
  "DLLs für andere Programme" \
  "Druckerdefinitionsdateien" \
  ".ws-Profile mit OpenPCOMM öffnen" \
  "Verknüpfung im Startmenü" \
  "Verknüpfung auf dem Desktop" \
  "Dateien für Programmierer" \
  "Gruppenrichtlinienvorlagen für Administratoren" \
  "OpenPCOMM-Profil" \
  "Ein Programm verwendet diese Datei. Schließen Sie OpenPCOMM und die Programme, die es steuern, und wählen Sie dann Wiederholen." \
  "Diese Option ist nicht richtig:" \
  "OpenPCOMM wird von Ihrem Computer entfernt. Ihre Profile und Einstellungen bleiben erhalten."

!insertmacro language Spanish \
  "OpenPCOMM (necesario)" \
  "DLL para otros programas" \
  "Archivos de definición de impresora" \
  "Abrir los perfiles .ws con OpenPCOMM" \
  "Acceso directo en el menú Inicio" \
  "Acceso directo en el escritorio" \
  "Archivos para programadores" \
  "Plantillas de directiva de grupo para administradores" \
  "Perfil de OpenPCOMM" \
  "Un programa usa este archivo. Cierre OpenPCOMM y los programas que lo controlan y, a continuación, seleccione Reintentar." \
  "Esta opción no es correcta:" \
  "Se quitará OpenPCOMM de su equipo. Sus perfiles y su configuración se conservan."

!insertmacro language French \
  "OpenPCOMM (nécessaire)" \
  "DLL pour d'autres programmes" \
  "Fichiers de définition d'imprimante" \
  "Ouvrir les profils .ws avec OpenPCOMM" \
  "Raccourci dans le menu Démarrer" \
  "Raccourci sur le bureau" \
  "Fichiers pour les programmeurs" \
  "Modèles de stratégie de groupe pour les administrateurs" \
  "Profil OpenPCOMM" \
  "Un programme utilise ce fichier. Fermez OpenPCOMM et les programmes qui le contrôlent, puis sélectionnez Réessayer." \
  "Cette option n'est pas correcte :" \
  "OpenPCOMM sera supprimé de votre ordinateur. Vos profils et vos paramètres sont conservés."

!insertmacro language Italian \
  "OpenPCOMM (necessario)" \
  "DLL per altri programmi" \
  "File di definizione della stampante" \
  "Apri i profili .ws con OpenPCOMM" \
  "Collegamento nel menu Start" \
  "Collegamento sul desktop" \
  "File per i programmatori" \
  "Modelli di Criteri di gruppo per gli amministratori" \
  "Profilo di OpenPCOMM" \
  "Un programma usa questo file. Chiudere OpenPCOMM e i programmi che lo controllano, quindi selezionare Riprova." \
  "Questa opzione non è corretta:" \
  "OpenPCOMM verrà rimosso dal computer. I profili e le impostazioni vengono conservati."

!insertmacro language Japanese \
  "OpenPCOMM (必須)" \
  "他のプログラム用の DLL" \
  "プリンター定義ファイル" \
  ".ws プロファイルを OpenPCOMM で開く" \
  "スタート メニューのショートカット" \
  "デスクトップのショートカット" \
  "プログラマー用のファイル" \
  "管理者用のグループ ポリシー テンプレート" \
  "OpenPCOMM プロファイル" \
  "プログラムがこのファイルを使用しています。OpenPCOMM と、それを制御するプログラムを閉じてから、[再試行] を選択してください。" \
  "このオプションは正しくありません:" \
  "OpenPCOMM をコンピューターから削除します。プロファイルと設定は残ります。"

!insertmacro language PortugueseBR \
  "OpenPCOMM (necessário)" \
  "DLLs para outros programas" \
  "Arquivos de definição de impressora" \
  "Abrir os perfis .ws com o OpenPCOMM" \
  "Atalho no menu Iniciar" \
  "Atalho na área de trabalho" \
  "Arquivos para programadores" \
  "Modelos de Política de Grupo para administradores" \
  "Perfil do OpenPCOMM" \
  "Um programa usa este arquivo. Feche o OpenPCOMM e os programas que o controlam e selecione Repetir." \
  "Esta opção não está correta:" \
  "O OpenPCOMM será removido do computador. Seus perfis e suas configurações são mantidos."
