; Copyright (c) 2026 Anthony Schemel
; SPDX-License-Identifier: MIT
;
; What Setup and the uninstaller say about the user's files, in each language of
; vestige.iss. Everything else they say comes with Inno Setup.
; %1 is a folder, or a version in NewerInstalled; %n is a new line.
; The compiler stops when a message is missing in a language.

[CustomMessages]

en.VestigeRunning=Vestige is running or updating, another setup of it is at work, or another program has one of its files open.%n%nClose it and try again in a few minutes. Nothing was changed.
en.ForeignFolder=In this folder, something named app, or with a name beginning with app.old or vestige-setup, is not known to be Vestige's:%n%n%1%n%nIt was left as it is. Move or rename it, or choose another folder, and run Setup again.
en.ForeignInOwnFolder=In this folder, something named app, or with a name beginning with app.old or vestige-setup, is not known to be Vestige's:%n%n%1%n%nIt was left as it is. Move or rename it, then try again.
en.FolderNotReady=Setup could not work in this folder:%n%n%1%n%nAll your files are still there. Restart the computer and try again.
en.OtherKindInstalled=Vestige was installed on this computer with its .msi file.%n%nUninstall it in Windows' list of apps first, then run this Setup again. Your own files are kept.
en.NewerInstalled=A newer version of Vestige is already installed: %1%n%nThis older one may not be able to read its files. Nothing was changed.
en.CannotWrite=You are not allowed to save files in this folder, or it cannot be reached:%n%n%1%n%nVestige needs that. Choose another folder, such as the one Setup suggested.
en.CannotWriteOwnFolder=Vestige is installed in this folder, but you are not allowed to save files there, or it cannot be reached:%n%n%1%n%nNothing was changed. Connect the drive if it is not there, or ask whoever looks after this computer to let you change this folder. Then run Setup again.
en.InstalledMeanwhile=Since this Setup was started, Vestige was installed in another folder, or that folder came back:%n%n%1%n%nNothing was changed. Close this Setup and run it again.
en.NotAllCarried=Vestige was installed, but some of your files could not be moved into it yet. Vestige tries again each time it starts.%n%nUntil then they are in the folders whose names begin with app.old, in:%n%n%1
en.InstallNotFinished=Vestige's installation was not finished. All your files are in the folders whose names begin with app, in:%n%n%1%n%nRun Setup again.
en.NotPutBack=Vestige was not installed, and Setup could not put everything back as it was. All your files are in the folders whose names begin with app, in:%n%n%1%n%nClose Vestige if it is running, and run Setup again.
en.UninstallNotFinished=Vestige was not removed completely. All your files are still in the folders whose names begin with app, in:%n%n%1%n%nDo not delete those folders by hand. Uninstall Vestige again.
en.HelperMissing=A file that is needed to remove Vestige is missing:%n%n%1%n%nNothing was changed. Run Vestige's Setup, which puts it back, then uninstall Vestige again. If the file goes missing again, a virus scanner may have taken it.
en.FilesStay=Vestige was removed. The files that are yours, or may be, are still in:%n%n%1
en.FilesStayInOldFolders=Vestige was removed, but some of your files could not be brought together. They are all still in the folders whose names begin with app, in:%n%n%1
en.FolderStays=Vestige was removed, but something in this folder could not be deleted. Another program may have it open:%n%n%1%n%nIf you had files of your own, they are in its folder app.
en.SettingsStay=Your settings are kept in:%n%n%1

de.VestigeRunning=Vestige läuft gerade oder wird aktualisiert, ein anderes Setup von Vestige arbeitet, oder ein anderes Programm hat eine seiner Dateien geöffnet.%n%nSchließen Sie es und versuchen Sie es in ein paar Minuten noch einmal. Es wurde nichts geändert.
de.ForeignFolder=In diesem Ordner gibt es etwas mit dem Namen app, oder mit einem Namen, der mit app.old oder vestige-setup beginnt, das nicht nachweislich zu Vestige gehört:%n%n%1%n%nEs wurde nicht verändert. Verschieben Sie es, benennen Sie es um oder wählen Sie einen anderen Ordner, und starten Sie das Setup erneut.
de.ForeignInOwnFolder=In diesem Ordner gibt es etwas mit dem Namen app, oder mit einem Namen, der mit app.old oder vestige-setup beginnt, das nicht nachweislich zu Vestige gehört:%n%n%1%n%nEs wurde nicht verändert. Verschieben Sie es oder benennen Sie es um, und versuchen Sie es noch einmal.
de.FolderNotReady=Das Setup konnte in diesem Ordner nicht arbeiten:%n%n%1%n%nAlle Ihre Dateien sind noch dort. Starten Sie den Computer neu und versuchen Sie es noch einmal.
de.OtherKindInstalled=Vestige wurde auf diesem Computer mit der .msi-Datei installiert.%n%nDeinstallieren Sie es zuerst in der App-Liste von Windows und starten Sie dann dieses Setup erneut. Ihre eigenen Dateien bleiben erhalten.
de.NewerInstalled=Eine neuere Version von Vestige ist bereits installiert: %1%n%nDiese ältere Version kann deren Dateien möglicherweise nicht lesen. Es wurde nichts geändert.
de.CannotWrite=Sie dürfen in diesem Ordner keine Dateien speichern, oder er ist nicht erreichbar:%n%n%1%n%nVestige braucht das. Wählen Sie einen anderen Ordner, zum Beispiel den vom Setup vorgeschlagenen.
de.CannotWriteOwnFolder=Vestige ist in diesem Ordner installiert, aber Sie dürfen dort keine Dateien speichern, oder er ist nicht erreichbar:%n%n%1%n%nEs wurde nichts geändert. Schließen Sie das Laufwerk an, falls es fehlt, oder bitten Sie die Person, die diesen Computer betreut, Ihnen Änderungen in diesem Ordner zu erlauben. Starten Sie dann das Setup erneut.
de.InstalledMeanwhile=Seit dem Start dieses Setups wurde Vestige in einem anderen Ordner installiert, oder dieser Ordner ist wieder da:%n%n%1%n%nEs wurde nichts geändert. Schließen Sie dieses Setup und starten Sie es erneut.
de.NotAllCarried=Vestige wurde installiert, aber einige Ihrer Dateien konnten noch nicht übernommen werden. Vestige versucht es bei jedem Start erneut.%n%nBis dahin liegen sie in den Ordnern, deren Namen mit app.old beginnen, in:%n%n%1
de.InstallNotFinished=Die Installation von Vestige wurde nicht abgeschlossen. Alle Ihre Dateien liegen in den Ordnern, deren Namen mit app beginnen, in:%n%n%1%n%nStarten Sie das Setup erneut.
de.NotPutBack=Vestige wurde nicht installiert, und das Setup konnte nicht alles in den alten Zustand zurückversetzen. Alle Ihre Dateien liegen in den Ordnern, deren Namen mit app beginnen, in:%n%n%1%n%nSchließen Sie Vestige, falls es läuft, und starten Sie das Setup erneut.
de.UninstallNotFinished=Vestige wurde nicht vollständig entfernt. Alle Ihre Dateien liegen noch in den Ordnern, deren Namen mit app beginnen, in:%n%n%1%n%nLöschen Sie diese Ordner nicht von Hand. Deinstallieren Sie Vestige erneut.
de.HelperMissing=Eine Datei, die zum Entfernen von Vestige gebraucht wird, fehlt:%n%n%1%n%nEs wurde nichts geändert. Starten Sie das Setup von Vestige, das sie wiederherstellt, und deinstallieren Sie Vestige dann erneut. Fehlt die Datei wieder, hat sie vielleicht ein Virenscanner entfernt.
de.FilesStay=Vestige wurde entfernt. Die Dateien, die Ihnen gehören oder gehören könnten, liegen noch in:%n%n%1
de.FilesStayInOldFolders=Vestige wurde entfernt, aber einige Ihrer Dateien konnten nicht zusammengeführt werden. Sie liegen alle noch in den Ordnern, deren Namen mit app beginnen, in:%n%n%1
de.FolderStays=Vestige wurde entfernt, aber etwas in diesem Ordner konnte nicht gelöscht werden. Vielleicht hat ein anderes Programm es geöffnet:%n%n%1%n%nFalls Sie eigene Dateien hatten, liegen sie dort im Ordner app.
de.SettingsStay=Ihre Einstellungen bleiben erhalten in:%n%n%1

el.VestigeRunning=Το Vestige εκτελείται ή ενημερώνεται, εκτελείται άλλη εγκατάστασή του, ή κάποιο άλλο πρόγραμμα έχει ανοιχτό ένα από τα αρχεία του.%n%nΚλείστε το και δοκιμάστε ξανά σε λίγα λεπτά. Δεν άλλαξε τίποτα.
el.ForeignFolder=Σε αυτόν τον φάκελο υπάρχει κάτι με όνομα app, ή με όνομα που αρχίζει από app.old ή vestige-setup, που δεν είναι βέβαιο ότι ανήκει στο Vestige:%n%n%1%n%nΈμεινε όπως ήταν. Μετακινήστε το ή μετονομάστε το, ή επιλέξτε άλλον φάκελο, και εκτελέστε ξανά την εγκατάσταση.
el.ForeignInOwnFolder=Σε αυτόν τον φάκελο υπάρχει κάτι με όνομα app, ή με όνομα που αρχίζει από app.old ή vestige-setup, που δεν είναι βέβαιο ότι ανήκει στο Vestige:%n%n%1%n%nΈμεινε όπως ήταν. Μετακινήστε το ή μετονομάστε το και δοκιμάστε ξανά.
el.FolderNotReady=Η εγκατάσταση δεν μπόρεσε να εργαστεί σε αυτόν τον φάκελο:%n%n%1%n%nΌλα τα αρχεία σας είναι ακόμη εκεί. Επανεκκινήστε τον υπολογιστή και δοκιμάστε ξανά.
el.OtherKindInstalled=Το Vestige εγκαταστάθηκε σε αυτόν τον υπολογιστή με το αρχείο .msi.%n%nΑπεγκαταστήστε το πρώτα από τη λίστα εφαρμογών των Windows και εκτελέστε ξανά αυτή την εγκατάσταση. Τα δικά σας αρχεία διατηρούνται.
el.NewerInstalled=Είναι ήδη εγκατεστημένη μια νεότερη έκδοση του Vestige: %1%n%nΑυτή η παλαιότερη ίσως δεν μπορεί να διαβάσει τα αρχεία της. Δεν άλλαξε τίποτα.
el.CannotWrite=Δεν επιτρέπεται να αποθηκεύσετε αρχεία σε αυτόν τον φάκελο ή δεν είναι προσβάσιμος:%n%n%1%n%nΤο Vestige το χρειάζεται. Επιλέξτε άλλον φάκελο, όπως αυτόν που πρότεινε η εγκατάσταση.
el.CannotWriteOwnFolder=Το Vestige είναι εγκατεστημένο σε αυτόν τον φάκελο, αλλά δεν επιτρέπεται να αποθηκεύσετε αρχεία εκεί ή δεν είναι προσβάσιμος:%n%n%1%n%nΔεν άλλαξε τίποτα. Συνδέστε τον δίσκο αν λείπει, ή ζητήστε από όποιον φροντίζει αυτόν τον υπολογιστή να σας επιτρέψει να αλλάζετε αυτόν τον φάκελο. Έπειτα εκτελέστε ξανά την εγκατάσταση.
el.InstalledMeanwhile=Από τότε που ξεκίνησε αυτή η εγκατάσταση, το Vestige εγκαταστάθηκε σε άλλον φάκελο ή ο φάκελος αυτός επανήλθε:%n%n%1%n%nΔεν άλλαξε τίποτα. Κλείστε αυτή την εγκατάσταση και εκτελέστε την ξανά.
el.NotAllCarried=Το Vestige εγκαταστάθηκε, αλλά ορισμένα από τα αρχεία σας δεν μπόρεσαν ακόμη να μεταφερθούν. Το Vestige προσπαθεί ξανά κάθε φορά που ξεκινά.%n%nΜέχρι τότε βρίσκονται στους φακέλους με όνομα που αρχίζει από app.old, στο:%n%n%1
el.InstallNotFinished=Η εγκατάσταση του Vestige δεν ολοκληρώθηκε. Όλα τα αρχεία σας βρίσκονται στους φακέλους με όνομα που αρχίζει από app, στο:%n%n%1%n%nΕκτελέστε ξανά την εγκατάσταση.
el.NotPutBack=Το Vestige δεν εγκαταστάθηκε και δεν ήταν δυνατό να επανέλθουν όλα όπως ήταν. Όλα τα αρχεία σας βρίσκονται στους φακέλους με όνομα που αρχίζει από app, στο:%n%n%1%n%nΚλείστε το Vestige αν εκτελείται και εκτελέστε ξανά την εγκατάσταση.
el.UninstallNotFinished=Το Vestige δεν αφαιρέθηκε πλήρως. Όλα τα αρχεία σας είναι ακόμη στους φακέλους με όνομα που αρχίζει από app, στο:%n%n%1%n%nΜη διαγράψετε αυτούς τους φακέλους μόνοι σας. Απεγκαταστήστε ξανά το Vestige.
el.HelperMissing=Λείπει ένα αρχείο που χρειάζεται για να αφαιρεθεί το Vestige:%n%n%1%n%nΔεν άλλαξε τίποτα. Εκτελέστε την εγκατάσταση του Vestige, που το επαναφέρει, και έπειτα απεγκαταστήστε ξανά το Vestige. Αν το αρχείο λείψει πάλι, ίσως το αφαίρεσε κάποιο πρόγραμμα προστασίας από ιούς.
el.FilesStay=Το Vestige αφαιρέθηκε. Τα αρχεία που είναι ή ίσως είναι δικά σας βρίσκονται ακόμη στο:%n%n%1
el.FilesStayInOldFolders=Το Vestige αφαιρέθηκε, αλλά ορισμένα από τα αρχεία σας δεν μπόρεσαν να συγκεντρωθούν. Βρίσκονται όλα ακόμη στους φακέλους με όνομα που αρχίζει από app, στο:%n%n%1
el.FolderStays=Το Vestige αφαιρέθηκε, αλλά κάτι σε αυτόν τον φάκελο δεν μπόρεσε να διαγραφεί. Ίσως το έχει ανοιχτό κάποιο άλλο πρόγραμμα:%n%n%1%n%nΑν είχατε δικά σας αρχεία, βρίσκονται εκεί στον φάκελο app.
el.SettingsStay=Οι ρυθμίσεις σας διατηρούνται στο:%n%n%1

es.VestigeRunning=Vestige se está ejecutando o actualizando, hay otra instalación de Vestige en curso, u otro programa tiene abierto uno de sus archivos.%n%nCiérrelo y vuelva a intentarlo dentro de unos minutos. No se ha cambiado nada.
es.ForeignFolder=En esta carpeta hay algo llamado app, o con un nombre que empieza por app.old o vestige-setup, que no consta que sea de Vestige:%n%n%1%n%nSe ha dejado como estaba. Muévalo o cámbiele el nombre, o elija otra carpeta, y vuelva a ejecutar la instalación.
es.ForeignInOwnFolder=En esta carpeta hay algo llamado app, o con un nombre que empieza por app.old o vestige-setup, que no consta que sea de Vestige:%n%n%1%n%nSe ha dejado como estaba. Muévalo o cámbiele el nombre y vuelva a intentarlo.
es.FolderNotReady=La instalación no pudo trabajar en esta carpeta:%n%n%1%n%nTodos sus archivos siguen ahí. Reinicie el equipo y vuelva a intentarlo.
es.OtherKindInstalled=Vestige se instaló en este equipo con su archivo .msi.%n%nDesinstálelo primero en la lista de aplicaciones de Windows y vuelva a ejecutar esta instalación. Sus propios archivos se conservan.
es.NewerInstalled=Ya está instalada una versión más reciente de Vestige: %1%n%nEsta versión anterior quizá no pueda leer sus archivos. No se ha cambiado nada.
es.CannotWrite=No tiene permiso para guardar archivos en esta carpeta, o no se puede acceder a ella:%n%n%1%n%nVestige lo necesita. Elija otra carpeta, por ejemplo la que propuso la instalación.
es.CannotWriteOwnFolder=Vestige está instalado en esta carpeta, pero no tiene permiso para guardar archivos en ella, o no se puede acceder a ella:%n%n%1%n%nNo se ha cambiado nada. Conecte la unidad si falta, o pida a quien se ocupa de este equipo que le permita cambiar esta carpeta. Después vuelva a ejecutar la instalación.
es.InstalledMeanwhile=Desde que se inició esta instalación, Vestige se ha instalado en otra carpeta, o esa carpeta ha vuelto a aparecer:%n%n%1%n%nNo se ha cambiado nada. Cierre esta instalación y vuelva a ejecutarla.
es.NotAllCarried=Vestige se ha instalado, pero algunos de sus archivos aún no se han podido trasladar. Vestige lo intenta de nuevo cada vez que se inicia.%n%nMientras tanto están en las carpetas cuyo nombre empieza por app.old, en:%n%n%1
es.InstallNotFinished=La instalación de Vestige no ha terminado. Todos sus archivos están en las carpetas cuyo nombre empieza por app, en:%n%n%1%n%nVuelva a ejecutar la instalación.
es.NotPutBack=Vestige no se ha instalado y no se ha podido dejar todo como estaba. Todos sus archivos están en las carpetas cuyo nombre empieza por app, en:%n%n%1%n%nCierre Vestige si se está ejecutando y vuelva a ejecutar la instalación.
es.UninstallNotFinished=Vestige no se ha eliminado por completo. Todos sus archivos siguen en las carpetas cuyo nombre empieza por app, en:%n%n%1%n%nNo borre esas carpetas a mano. Vuelva a desinstalar Vestige.
es.HelperMissing=Falta un archivo necesario para eliminar Vestige:%n%n%1%n%nNo se ha cambiado nada. Ejecute la instalación de Vestige, que lo repone, y vuelva a desinstalar Vestige. Si el archivo vuelve a faltar, puede que lo haya quitado un antivirus.
es.FilesStay=Vestige se ha eliminado. Los archivos que son suyos, o pueden serlo, siguen en:%n%n%1
es.FilesStayInOldFolders=Vestige se ha eliminado, pero algunos de sus archivos no se han podido reunir. Todos siguen en las carpetas cuyo nombre empieza por app, en:%n%n%1
es.FolderStays=Vestige se ha eliminado, pero algo de esta carpeta no se ha podido borrar. Puede que otro programa lo tenga abierto:%n%n%1%n%nSi tenía archivos propios, están allí, en la carpeta app.
es.SettingsStay=Su configuración se conserva en:%n%n%1

fr.VestigeRunning=Vestige est en cours d'exécution ou de mise à jour, une autre installation de Vestige est en cours, ou un autre programme a ouvert un de ses fichiers.%n%nFermez-le et réessayez dans quelques minutes. Rien n'a été modifié.
fr.ForeignFolder=Dans ce dossier, un élément nommé app, ou dont le nom commence par app.old ou vestige-setup, n'appartient pas à Vestige de façon certaine :%n%n%1%n%nIl a été laissé tel quel. Déplacez-le ou renommez-le, ou choisissez un autre dossier, puis relancez l'installation.
fr.ForeignInOwnFolder=Dans ce dossier, un élément nommé app, ou dont le nom commence par app.old ou vestige-setup, n'appartient pas à Vestige de façon certaine :%n%n%1%n%nIl a été laissé tel quel. Déplacez-le ou renommez-le, puis réessayez.
fr.FolderNotReady=L'installation n'a pas pu travailler dans ce dossier :%n%n%1%n%nTous vos fichiers y sont encore. Redémarrez l'ordinateur et réessayez.
fr.OtherKindInstalled=Vestige a été installé sur cet ordinateur avec son fichier .msi.%n%nDésinstallez-le d'abord dans la liste des applications de Windows, puis relancez cette installation. Vos propres fichiers sont conservés.
fr.NewerInstalled=Une version plus récente de Vestige est déjà installée : %1%n%nCette version plus ancienne ne pourrait peut-être pas lire ses fichiers. Rien n'a été modifié.
fr.CannotWrite=Vous n'avez pas le droit d'enregistrer des fichiers dans ce dossier, ou il est inaccessible :%n%n%1%n%nVestige en a besoin. Choisissez un autre dossier, par exemple celui que l'installation proposait.
fr.CannotWriteOwnFolder=Vestige est installé dans ce dossier, mais vous n'avez pas le droit d'y enregistrer des fichiers, ou il est inaccessible :%n%n%1%n%nRien n'a été modifié. Branchez le lecteur s'il manque, ou demandez à la personne qui s'occupe de cet ordinateur de vous laisser modifier ce dossier. Relancez ensuite l'installation.
fr.InstalledMeanwhile=Depuis le lancement de cette installation, Vestige a été installé dans un autre dossier, ou ce dossier est réapparu :%n%n%1%n%nRien n'a été modifié. Fermez cette installation et relancez-la.
fr.NotAllCarried=Vestige a été installé, mais certains de vos fichiers n'ont pas encore pu y être déplacés. Vestige réessaie à chaque démarrage.%n%nEn attendant, ils sont dans les dossiers dont le nom commence par app.old, dans :%n%n%1
fr.InstallNotFinished=L'installation de Vestige n'est pas terminée. Tous vos fichiers sont dans les dossiers dont le nom commence par app, dans :%n%n%1%n%nRelancez l'installation.
fr.NotPutBack=Vestige n'a pas été installé, et tout n'a pas pu être remis en l'état. Tous vos fichiers sont dans les dossiers dont le nom commence par app, dans :%n%n%1%n%nFermez Vestige s'il est ouvert, puis relancez l'installation.
fr.UninstallNotFinished=Vestige n'a pas été supprimé complètement. Tous vos fichiers sont encore dans les dossiers dont le nom commence par app, dans :%n%n%1%n%nNe supprimez pas ces dossiers vous-même. Désinstallez Vestige à nouveau.
fr.HelperMissing=Un fichier nécessaire pour supprimer Vestige est absent :%n%n%1%n%nRien n'a été modifié. Lancez l'installation de Vestige, qui le remet en place, puis désinstallez Vestige à nouveau. Si le fichier disparaît encore, un antivirus l'a peut-être retiré.
fr.FilesStay=Vestige a été supprimé. Les fichiers qui sont à vous, ou qui pourraient l'être, sont encore dans :%n%n%1
fr.FilesStayInOldFolders=Vestige a été supprimé, mais certains de vos fichiers n'ont pas pu être rassemblés. Ils sont tous encore dans les dossiers dont le nom commence par app, dans :%n%n%1
fr.FolderStays=Vestige a été supprimé, mais un élément de ce dossier n'a pas pu l'être. Un autre programme l'a peut-être ouvert :%n%n%1%n%nSi vous aviez vos propres fichiers, ils y sont, dans le dossier app.
fr.SettingsStay=Vos réglages sont conservés dans :%n%n%1

he.VestigeRunning=Vestige פועלת או מתעדכנת, התקנה אחרת שלה פועלת, או שתוכנה אחרת פתחה אחד מהקבצים שלה.%n%nסגרו אותה ונסו שוב בעוד כמה דקות. דבר לא השתנה.
he.ForeignFolder=בתיקייה הזאת יש פריט בשם app, או בשם שמתחיל ב-app.old או ב-vestige-setup, שלא ידוע שהוא שייך ל-Vestige:%n%n%1%n%nהוא נשאר כפי שהיה. העבירו אותו או שנו את שמו, או בחרו תיקייה אחרת, והפעילו שוב את ההתקנה.
he.ForeignInOwnFolder=בתיקייה הזאת יש פריט בשם app, או בשם שמתחיל ב-app.old או ב-vestige-setup, שלא ידוע שהוא שייך ל-Vestige:%n%n%1%n%nהוא נשאר כפי שהיה. העבירו אותו או שנו את שמו, ונסו שוב.
he.FolderNotReady=ההתקנה לא הצליחה לעבוד בתיקייה הזאת:%n%n%1%n%nכל הקבצים שלכם עדיין שם. הפעילו מחדש את המחשב ונסו שוב.
he.OtherKindInstalled=Vestige הותקנה במחשב הזה באמצעות קובץ ה-msi שלה.%n%nהסירו אותה תחילה ברשימת האפליקציות של Windows, ואז הפעילו שוב את ההתקנה הזאת. הקבצים שלכם נשמרים.
he.NewerInstalled=גרסה חדשה יותר של Vestige כבר מותקנת: %1%n%nייתכן שהגרסה הישנה הזאת לא תוכל לקרוא את הקבצים שלה. דבר לא השתנה.
he.CannotWrite=אין לכם הרשאה לשמור קבצים בתיקייה הזאת, או שאי אפשר להגיע אליה:%n%n%1%n%nVestige זקוקה לכך. בחרו תיקייה אחרת, למשל זו שההתקנה הציעה.
he.CannotWriteOwnFolder=Vestige מותקנת בתיקייה הזאת, אבל אין לכם הרשאה לשמור בה קבצים, או שאי אפשר להגיע אליה:%n%n%1%n%nדבר לא השתנה. חברו את הכונן אם הוא חסר, או בקשו ממי שמטפל במחשב הזה לאפשר לכם לשנות את התיקייה. אחר כך הפעילו שוב את ההתקנה.
he.InstalledMeanwhile=מאז שההתקנה הזאת הופעלה, Vestige הותקנה בתיקייה אחרת, או שהתיקייה הזאת חזרה:%n%n%1%n%nדבר לא השתנה. סגרו את ההתקנה הזאת והפעילו אותה שוב.
he.NotAllCarried=Vestige הותקנה, אבל חלק מהקבצים שלכם עדיין לא הועברו אליה. Vestige תנסה שוב בכל הפעלה.%n%nעד אז הם נמצאים בתיקיות ששמן מתחיל ב-app.old, בתוך:%n%n%1
he.InstallNotFinished=ההתקנה של Vestige לא הסתיימה. כל הקבצים שלכם נמצאים בתיקיות ששמן מתחיל ב-app, בתוך:%n%n%1%n%nהפעילו שוב את ההתקנה.
he.NotPutBack=Vestige לא הותקנה, וההתקנה לא הצליחה להחזיר הכול למצבו הקודם. כל הקבצים שלכם נמצאים בתיקיות ששמן מתחיל ב-app, בתוך:%n%n%1%n%nסגרו את Vestige אם היא פועלת, והפעילו שוב את ההתקנה.
he.UninstallNotFinished=Vestige לא הוסרה לגמרי. כל הקבצים שלכם עדיין נמצאים בתיקיות ששמן מתחיל ב-app, בתוך:%n%n%1%n%nאל תמחקו את התיקיות האלה בעצמכם. הסירו שוב את Vestige.
he.HelperMissing=חסר קובץ שדרוש כדי להסיר את Vestige:%n%n%1%n%nדבר לא השתנה. הפעילו את ההתקנה של Vestige, שמחזירה אותו, ואז הסירו שוב את Vestige. אם הקובץ ייעלם שוב, ייתכן שתוכנת אנטי-וירוס הסירה אותו.
he.FilesStay=Vestige הוסרה. הקבצים ששייכים לכם, או שאולי שייכים לכם, עדיין נמצאים בתוך:%n%n%1
he.FilesStayInOldFolders=Vestige הוסרה, אבל לא היה אפשר לרכז חלק מהקבצים שלכם. כולם עדיין נמצאים בתיקיות ששמן מתחיל ב-app, בתוך:%n%n%1
he.FolderStays=Vestige הוסרה, אבל לא היה אפשר למחוק משהו בתיקייה הזאת. ייתכן שתוכנה אחרת פתחה אותו:%n%n%1%n%nאם היו לכם קבצים משלכם, הם נמצאים שם בתיקייה app.
he.SettingsStay=ההגדרות שלכם נשמרות בתוך:%n%n%1

it.VestigeRunning=Vestige è in esecuzione o in aggiornamento, è in corso un'altra installazione di Vestige, oppure un altro programma ha aperto uno dei suoi file.%n%nChiuderlo e riprovare tra qualche minuto. Non è stato modificato nulla.
it.ForeignFolder=In questa cartella c'è un elemento chiamato app, o il cui nome inizia con app.old o vestige-setup, che non risulta essere di Vestige:%n%n%1%n%nÈ stato lasciato com'era. Spostarlo o rinominarlo, oppure scegliere un'altra cartella, e avviare di nuovo l'installazione.
it.ForeignInOwnFolder=In questa cartella c'è un elemento chiamato app, o il cui nome inizia con app.old o vestige-setup, che non risulta essere di Vestige:%n%n%1%n%nÈ stato lasciato com'era. Spostarlo o rinominarlo, poi riprovare.
it.FolderNotReady=L'installazione non è riuscita a lavorare in questa cartella:%n%n%1%n%nTutti i tuoi file sono ancora lì. Riavviare il computer e riprovare.
it.OtherKindInstalled=Vestige è stato installato su questo computer con il suo file .msi.%n%nDisinstallarlo prima dall'elenco delle app di Windows, poi avviare di nuovo questa installazione. I tuoi file vengono conservati.
it.NewerInstalled=È già installata una versione più recente di Vestige: %1%n%nQuesta versione precedente potrebbe non riuscire a leggerne i file. Non è stato modificato nulla.
it.CannotWrite=Non hai il permesso di salvare file in questa cartella, oppure la cartella non è raggiungibile:%n%n%1%n%nVestige ne ha bisogno. Scegliere un'altra cartella, per esempio quella proposta dall'installazione.
it.CannotWriteOwnFolder=Vestige è installato in questa cartella, ma non hai il permesso di salvarvi file, oppure la cartella non è raggiungibile:%n%n%1%n%nNon è stato modificato nulla. Collegare l'unità se manca, oppure chiedere a chi si occupa di questo computer il permesso di modificare la cartella. Poi avviare di nuovo l'installazione.
it.InstalledMeanwhile=Da quando è stata avviata questa installazione, Vestige è stato installato in un'altra cartella, oppure quella cartella è tornata disponibile:%n%n%1%n%nNon è stato modificato nulla. Chiudere questa installazione e avviarla di nuovo.
it.NotAllCarried=Vestige è stato installato, ma alcuni dei tuoi file non sono ancora stati trasferiti. Vestige riprova a ogni avvio.%n%nFino ad allora si trovano nelle cartelle il cui nome inizia con app.old, in:%n%n%1
it.InstallNotFinished=L'installazione di Vestige non è terminata. Tutti i tuoi file sono nelle cartelle il cui nome inizia con app, in:%n%n%1%n%nAvviare di nuovo l'installazione.
it.NotPutBack=Vestige non è stato installato e non è stato possibile ripristinare tutto com'era. Tutti i tuoi file sono nelle cartelle il cui nome inizia con app, in:%n%n%1%n%nChiudere Vestige se è in esecuzione e avviare di nuovo l'installazione.
it.UninstallNotFinished=Vestige non è stato rimosso completamente. Tutti i tuoi file sono ancora nelle cartelle il cui nome inizia con app, in:%n%n%1%n%nNon eliminare quelle cartelle a mano. Disinstallare di nuovo Vestige.
it.HelperMissing=Manca un file necessario per rimuovere Vestige:%n%n%1%n%nNon è stato modificato nulla. Avviare l'installazione di Vestige, che lo ripristina, poi disinstallare di nuovo Vestige. Se il file scompare ancora, forse lo ha rimosso un antivirus.
it.FilesStay=Vestige è stato rimosso. I file che sono tuoi, o potrebbero esserlo, si trovano ancora in:%n%n%1
it.FilesStayInOldFolders=Vestige è stato rimosso, ma non è stato possibile riunire alcuni dei tuoi file. Sono tutti ancora nelle cartelle il cui nome inizia con app, in:%n%n%1
it.FolderStays=Vestige è stato rimosso, ma non è stato possibile eliminare qualcosa in questa cartella. Un altro programma potrebbe averlo aperto:%n%n%1%n%nSe avevi file tuoi, si trovano lì, nella cartella app.
it.SettingsStay=Le tue impostazioni sono conservate in:%n%n%1

ptbr.VestigeRunning=O Vestige está em execução ou sendo atualizado, outra instalação dele está em andamento, ou outro programa está com um dos arquivos dele aberto.%n%nFeche-o e tente novamente em alguns minutos. Nada foi alterado.
ptbr.ForeignFolder=Nesta pasta há algo chamado app, ou com um nome que começa com app.old ou vestige-setup, que não se sabe se é do Vestige:%n%n%1%n%nFoi deixado como estava. Mova-o ou renomeie-o, ou escolha outra pasta, e execute a instalação novamente.
ptbr.ForeignInOwnFolder=Nesta pasta há algo chamado app, ou com um nome que começa com app.old ou vestige-setup, que não se sabe se é do Vestige:%n%n%1%n%nEle foi deixado como estava. Mova-o ou renomeie-o e tente novamente.
ptbr.FolderNotReady=A instalação não conseguiu trabalhar nesta pasta:%n%n%1%n%nTodos os seus arquivos ainda estão lá. Reinicie o computador e tente novamente.
ptbr.OtherKindInstalled=O Vestige foi instalado neste computador com o arquivo .msi dele.%n%nDesinstale-o primeiro na lista de aplicativos do Windows e depois execute esta instalação novamente. Os seus próprios arquivos são mantidos.
ptbr.NewerInstalled=Uma versão mais nova do Vestige já está instalada: %1%n%nEsta versão mais antiga talvez não consiga ler os arquivos dela. Nada foi alterado.
ptbr.CannotWrite=Você não tem permissão para salvar arquivos nesta pasta, ou ela não pode ser acessada:%n%n%1%n%nO Vestige precisa disso. Escolha outra pasta, como a que a instalação sugeriu.
ptbr.CannotWriteOwnFolder=O Vestige está instalado nesta pasta, mas você não tem permissão para salvar arquivos nela, ou ela não está acessível:%n%n%1%n%nNada foi alterado. Conecte a unidade se ela estiver faltando, ou peça a quem cuida deste computador que permita que você altere esta pasta. Depois execute a instalação novamente.
ptbr.InstalledMeanwhile=Desde que esta instalação foi iniciada, o Vestige foi instalado em outra pasta, ou essa pasta voltou a aparecer:%n%n%1%n%nNada foi alterado. Feche esta instalação e execute-a novamente.
ptbr.NotAllCarried=O Vestige foi instalado, mas alguns dos seus arquivos ainda não puderam ser movidos para ele. O Vestige tenta novamente cada vez que é iniciado.%n%nAté lá, eles estão nas pastas cujos nomes começam com app.old, em:%n%n%1
ptbr.InstallNotFinished=A instalação do Vestige não foi concluída. Todos os seus arquivos estão nas pastas cujos nomes começam com app, em:%n%n%1%n%nExecute a instalação novamente.
ptbr.NotPutBack=O Vestige não foi instalado, e não foi possível deixar tudo como estava. Todos os seus arquivos estão nas pastas cujos nomes começam com app, em:%n%n%1%n%nFeche o Vestige se estiver em execução e execute a instalação novamente.
ptbr.UninstallNotFinished=O Vestige não foi removido por completo. Todos os seus arquivos ainda estão nas pastas cujos nomes começam com app, em:%n%n%1%n%nNão exclua essas pastas manualmente. Desinstale o Vestige novamente.
ptbr.HelperMissing=Falta um arquivo necessário para remover o Vestige:%n%n%1%n%nNada foi alterado. Execute a instalação do Vestige, que o repõe, e desinstale o Vestige novamente. Se o arquivo sumir de novo, um antivírus pode tê-lo removido.
ptbr.FilesStay=O Vestige foi removido. Os arquivos que são seus, ou que podem ser, ainda estão em:%n%n%1
ptbr.FilesStayInOldFolders=O Vestige foi removido, mas não foi possível reunir alguns dos seus arquivos. Todos ainda estão nas pastas cujos nomes começam com app, em:%n%n%1
ptbr.FolderStays=O Vestige foi removido, mas não foi possível excluir algo desta pasta. Outro programa pode estar com ele aberto:%n%n%1%n%nSe você tinha arquivos próprios, eles estão lá, na pasta app.
ptbr.SettingsStay=As suas configurações são mantidas em:%n%n%1
