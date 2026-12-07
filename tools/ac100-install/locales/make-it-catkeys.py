import sys
T = {
"Also install U-Boot on the internal memory: the power button then starts the AC100, without the PC":
 "Installa anche U-Boot nella memoria interna: così l'AC100 si avvia con il tasto di accensione, senza il PC",
"U-Boot is not installed yet: start the AC100 from the PC once more, as now but without the microSD card. U-Boot then installs itself on the internal memory, shows how it went and waits for a key. From then on the power button starts the AC100.":
 "U-Boot non è ancora installato: avvia l'AC100 dal PC ancora una volta, come ora ma senza la microSD. U-Boot si installa nella memoria interna, mostra com'è andata e aspetta un tasto. Da allora basta il tasto di accensione.",
"U-Boot could not be prepared for the internal memory: see the details. RenkuOS is installed all the same.":
 "Non è stato possibile preparare U-Boot per la memoria interna: vedi i dettagli. RenkuOS è comunque installato.",
"The internal memory is prepared (step 1 of 2 is done). Now the system running from the microSD card, home folder included, is copied to it.":
 "La memoria interna è pronta (il passo 1 di 2 è fatto). Ora ci viene copiato il sistema avviato dalla microSD, cartella home compresa.",
"Ready to install (step 2 of 2)": "Pronto per l'installazione (passo 2 di 2)",
"The new partition table is written. Haiku reads it when it starts: restart the AC100 from the microSD card, then open \"Install to internal memory\" again for step 2.\n\nIf U-Boot was sent from the PC with tegrarcm, the AC100 does not come back by itself: switch it off and start it from the PC again, as the first time.":
 "La nuova tabella delle partizioni è scritta. Haiku la legge all'avvio: riavvia l'AC100 dalla microSD, poi apri di nuovo \"Installa nella memoria interna\" per il passo 2.\n\nSe U-Boot è stato inviato dal PC con tegrarcm, l'AC100 non si riavvia da solo: spegnilo e riavvialo dal PC, come la prima volta.",
"Done": "Fatto",
"Ready to install": "Pronto per l'installazione",
"Restart": "Riavvia",
"The installation stopped": "L'installazione si è fermata",
"%size% GB": "%size% GB",
"RenkuOS is on the internal memory. Switch the AC100 off, remove the microSD card and start it again: U-Boot then starts RenkuOS from the internal memory.":
 "RenkuOS è nella memoria interna. Spegni l'AC100, togli la microSD e riaccendilo: U-Boot avvierà RenkuOS dalla memoria interna.",
"A RenkuOS image was written straight to the internal memory: this overwrote the boot data the installer keeps, and it cannot install from here. Restore the backup of the internal memory, or Android, first: see INSTALL.md.":
 "Un'immagine di RenkuOS è stata scritta direttamente nella memoria interna: ha sovrascritto i dati di avvio che l'installazione conserva, e da qui non si può installare. Ripristina prima la copia della memoria interna, o Android: vedi INSTALL.md.",
"Restart needed (step 1 of 2 done)": "Serve un riavvio (passo 1 di 2 completato)",
"RenkuOS is not running from the microSD card. Start the AC100 from the microSD card with the RenkuOS image, then open \"Install to internal memory\" there.":
 "RenkuOS non è avviato dalla microSD. Avvia l'AC100 dalla microSD con l'immagine di RenkuOS, poi apri lì \"Installa nella memoria interna\".",
"Details:": "Dettagli:",
"The installation has two steps, with a restart from the microSD card between them.":
 "L'installazione ha due passi, con un riavvio dalla microSD tra l'uno e l'altro.",
"RenkuOS gets %room%, all the internal memory after its first 48 MB; the system takes %used% of it.":
 "A RenkuOS vanno %room%, tutta la memoria interna dopo i primi 48 MB; il sistema ne occupa %used%.",
"Copying the home folder": "Copia della cartella home",
"Checking the internal memory": "Controllo della memoria interna",
"Ready to install (step 1 of 2)": "Pronto per l'installazione (passo 1 di 2)",
"Copying the boot files": "Copia dei file di avvio",
"Install again": "Installa di nuovo",
"No internal memory of 8, 16 or 32 GB was found.": "Non è stata trovata una memoria interna da 8, 16 o 32 GB.",
"Copying the system": "Copia del sistema",
"The new partition table is written. Haiku reads it when it starts: restart the AC100 from the microSD card, then open \"Install to internal memory\" again for step 2.":
 "La nuova tabella delle partizioni è scritta. Haiku la legge all'avvio: riavvia l'AC100 dalla microSD, poi apri di nuovo \"Installa nella memoria interna\" per il passo 2.",
"Preparing the internal memory": "Preparazione della memoria interna",
"The installer stopped. What it said is in the details below.": "L'installazione si è fermata. Quello che ha scritto è nei dettagli qui sotto.",
"RenkuOS cannot be installed": "RenkuOS non può essere installato",
"The first 16 MB of the internal memory, with the boot data of the AC100, are never touched.":
 "I primi 16 MB della memoria interna, con i dati di avvio dell'AC100, non vengono mai toccati.",
"Writing everything to the memory": "Scrittura di tutto nella memoria",
"\"Install again\" repeats the installation.": "\"Installa di nuovo\" ripete l'installazione.",
"Cancel": "Annulla",
"THE FIRST 16 MB OF THE INTERNAL MEMORY CHANGED. Do not switch the AC100 off: copy the log (/boot/home/ac100-install.log) and ask for help.":
 "I PRIMI 16 MB DELLA MEMORIA INTERNA SONO CAMBIATI. Non spegnere l'AC100: copia il registro (/boot/home/ac100-install.log) e chiedi aiuto.",
"Looking at the internal memory (eMMC) of this AC100. Nothing is written yet.":
 "Esame della memoria interna (eMMC) di questo AC100. Non viene ancora scritto niente.",
"Internal memory: %size%.": "Memoria interna: %size%.",
"Everything on the internal memory after its first 16 MB is erased: Android and its data, or an earlier RenkuOS with its files.\n\nIf it holds anything you want to keep, copy the whole internal memory to the PC first (U-Boot, \"Internal eMMC as USB disk\").\n\nErase the internal memory and install RenkuOS?":
 "Tutto quello che c'è nella memoria interna dopo i primi 16 MB viene cancellato: Android e i suoi dati, o un RenkuOS precedente con i suoi file.\n\nSe contiene qualcosa che vuoi tenere, copia prima tutta la memoria interna sul PC (U-Boot, \"Internal eMMC as USB disk\").\n\nCancellare la memoria interna e installare RenkuOS?",
"Install\u2026": "Installa\u2026",
"This replaces Android, or whatever is on the internal memory now, with the system running from the microSD card, home folder included.":
 "Android, o quello che c'è ora nella memoria interna, viene sostituito dal sistema avviato dalla microSD, cartella home compresa.",
"Erase and install": "Cancella e installa",
"Install": "Installa",
"Formatting the internal memory, then copying the system and the home folder. This takes a while: do not switch the AC100 off.":
 "Formattazione della memoria interna, poi copia del sistema e della cartella home. Ci vuole un po': non spegnere l'AC100.",
"Install to internal memory": "Installa nella memoria interna",
"The internal memory has neither the original Android layout nor an earlier installation of RenkuOS, so the installer does not know what it would erase. Restore the backup of the internal memory, or Android, first: see INSTALL.md.":
 "La memoria interna non ha né le partizioni originali di Android né un'installazione precedente di RenkuOS, quindi l'installazione non sa cosa cancellerebbe. Ripristina prima la copia della memoria interna, o Android: vedi INSTALL.md.",
"RenkuOS is installed": "RenkuOS è installato",
"RenkuOS is already installed on the internal memory. Installing again replaces it, and its home folder, with the system running from the microSD card.":
 "RenkuOS è già installato nella memoria interna. Installandolo di nuovo viene sostituito, con la sua cartella home, dal sistema avviato dalla microSD.",
"Formatting": "Formattazione",
"Close": "Chiudi",
"Installing": "Installazione in corso",
"Check again": "Controlla di nuovo",
"Writing the new partition table.": "Scrittura della nuova tabella delle partizioni.",
"The system on the microSD card (%used%) does not fit in the %room% of the internal memory, with %spare% to spare. Delete some files and try again.":
 "Il sistema sulla microSD (%used%) non entra nei %room% della memoria interna con %spare% di margine. Cancella qualche file e riprova.",
"The RenkuOS volume on the internal memory has %total%, %free% of them free.":
 "Il volume di RenkuOS nella memoria interna ha %total%, di cui %free% liberi.",
"Prepare the memory\u2026": "Prepara la memoria\u2026",
'WARNING: this AC100 was started by U-Boot %version%, not by the RenkuOS one.':
 'ATTENZIONE: questo AC100 è stato avviato da U-Boot %version%, non da quello di RenkuOS.',
'WARNING: this AC100 was started by an older U-Boot, not by the RenkuOS one.':
 'ATTENZIONE: questo AC100 è stato avviato da un U-Boot più vecchio, non da quello di RenkuOS.',
'Other U-Boot versions most likely do not find RenkuOS on the internal memory. Install only if you will start the AC100 with the RenkuOS U-Boot: from the PC with tegrarcm, or installed on the internal memory with the option below.':
 "Le altre versioni di U-Boot molto probabilmente non trovano RenkuOS nella memoria interna. Installa solo se poi avvierai l'AC100 con l'U-Boot di RenkuOS: dal PC con tegrarcm, oppure installato nella memoria interna con l'opzione qui sotto.",
}
def un(s): return s.replace('\\n','\n').replace('\\t','\t').replace('\\"','"').replace('\\\\','\\')
def esc(s): return s.replace('\\','\\\\').replace('\n','\\n').replace('\t','\\t').replace('"','\\"')
lines=open(sys.argv[1],encoding='utf-8').read().split('\n')
head=lines[0].split('\t'); head[1]='italian'
out=['\t'.join(head)]; missing=[]
for l in lines[1:]:
    if not l: continue
    k,ctx,cmt,tr=l.split('\t')
    key=un(k)
    if key not in T: missing.append(key); continue
    out.append('\t'.join([k,ctx,cmt,esc(T[key])]))
open(sys.argv[2],'w',encoding='utf-8').write('\n'.join(out)+'\n')
print("missing:",missing, "unused:", set(T)-set(un(l.split('\t')[0]) for l in lines[1:] if l))
