#pragma once

#include "santos/types.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>

namespace santos::i18n {

// Exact 1:1 mapping with GTA V native GET_CURRENT_LANGUAGE (0x2BDD44CC428A7EAE).
enum class UiLanguage : uint8_t {
    En   = 0,   // English
    Fr   = 1,   // Français
    De   = 2,   // Deutsch
    It   = 3,   // Italiano
    Es   = 4,   // Español (ES)
    PtBr = 5,   // Português (BR)
    Pl   = 6,   // Polski
    Ru   = 7,   // Русский
    Ko   = 8,   // 한국어
    ZhTw = 9,   // 繁體中文
    Ja   = 10,  // 日本語
    EsMx = 11,  // Español (MX)
    ZhCn = 12,  // 简体中文
    Count = 13
};

inline UiLanguage FromGtaLanguageId(int id) noexcept {
    if (id >= 0 && id < static_cast<int>(UiLanguage::Count)) {
        return static_cast<UiLanguage>(id);
    }
    return UiLanguage::En;
}

inline const char* ToCode(UiLanguage lang) noexcept {
    switch (lang) {
        case UiLanguage::En:   return "en";
        case UiLanguage::Fr:   return "fr";
        case UiLanguage::De:   return "de";
        case UiLanguage::It:   return "it";
        case UiLanguage::Es:   return "es";
        case UiLanguage::PtBr: return "pt-BR";
        case UiLanguage::Pl:   return "pl";
        case UiLanguage::Ru:   return "ru";
        case UiLanguage::Ko:   return "ko";
        case UiLanguage::ZhTw: return "zh-TW";
        case UiLanguage::Ja:   return "ja";
        case UiLanguage::EsMx: return "es-MX";
        case UiLanguage::ZhCn: return "zh-CN";
        default:               return "en";
    }
}

inline UiLanguage FromCode(const std::string& raw) noexcept {
    std::string s = raw;
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (s == "ko" || s.rfind("ko-", 0) == 0) return UiLanguage::Ko;
    if (s == "ja" || s.rfind("ja-", 0) == 0) return UiLanguage::Ja;
    if (s == "zh-tw" || s == "zh-hk" || s == "zh-mo" || s == "zh-hant") return UiLanguage::ZhTw;
    if (s == "zh-cn" || s == "zh-sg" || s == "zh-hans" || s == "zh") return UiLanguage::ZhCn;
    if (s == "fr" || s.rfind("fr-", 0) == 0) return UiLanguage::Fr;
    if (s == "de" || s.rfind("de-", 0) == 0) return UiLanguage::De;
    if (s == "it" || s.rfind("it-", 0) == 0) return UiLanguage::It;
    if (s == "es-mx" || s == "es-419") return UiLanguage::EsMx;
    if (s == "es" || s.rfind("es-", 0) == 0) return UiLanguage::Es;
    if (s == "pt-br" || s == "pt" || s.rfind("pt-", 0) == 0) return UiLanguage::PtBr;
    if (s == "pl" || s.rfind("pl-", 0) == 0) return UiLanguage::Pl;
    if (s == "ru" || s.rfind("ru-", 0) == 0) return UiLanguage::Ru;
    return UiLanguage::En;
}

inline UiLanguage DetectSystemLanguage() noexcept {
    const LANGID langId = GetUserDefaultUILanguage();
    const WORD primary  = PRIMARYLANGID(langId);
    const WORD sub      = SUBLANGID(langId);
    switch (primary) {
        case LANG_KOREAN:     return UiLanguage::Ko;
        case LANG_JAPANESE:   return UiLanguage::Ja;
        case LANG_FRENCH:     return UiLanguage::Fr;
        case LANG_GERMAN:     return UiLanguage::De;
        case LANG_ITALIAN:    return UiLanguage::It;
        case LANG_PORTUGUESE: return UiLanguage::PtBr;
        case LANG_POLISH:     return UiLanguage::Pl;
        case LANG_RUSSIAN:    return UiLanguage::Ru;
        case LANG_SPANISH:
            return (sub == SUBLANG_SPANISH_MEXICAN) ? UiLanguage::EsMx : UiLanguage::Es;
        case LANG_CHINESE:
            return (sub == SUBLANG_CHINESE_TRADITIONAL ||
                    sub == SUBLANG_CHINESE_HONGKONG ||
                    sub == SUBLANG_CHINESE_MACAU)
                       ? UiLanguage::ZhTw
                       : UiLanguage::ZhCn;
        default:
            return UiLanguage::En;
    }
}

inline UiLanguage ResolveLanguage(const std::string& configCode, int gtaLanguageId = -1) noexcept {
    if (!configCode.empty() && configCode != "auto") {
        return FromCode(configCode);
    }
    if (gtaLanguageId >= 0 && gtaLanguageId < static_cast<int>(UiLanguage::Count)) {
        return FromGtaLanguageId(gtaLanguageId);
    }
    return DetectSystemLanguage();
}

inline std::wstring Utf8ToWide(const char* utf8) {
    if (!utf8 || !*utf8) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring w(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), len - 1);
    return w;
}

struct UiStrings {
    // In-game GTA V prompts (GTA text formatting tags preserved)
    const char* helpEnterStandby;
    const char* helpStandbyControls;
    const char* helpActivePcControls;

    // Session state labels
    const char* stateNoSignal;
    const char* stateBooting;
    const char* stateActivePc;
    const char* stateShuttingDown;
    const char* stateUnknown;

    // Tray menu
    const char* trayOpenWebPrefix;
    const char* trayOpenFolder;
    const char* trayHideShell;
    const char* trayExit;

    // Desktop shell
    const char* shellWallpaperTitle;
    const char* shellPowerOffIcon;
    const char* shellWatermark;
    const char* shellMenuPowerOff;
    const char* shellMenuDelete;
    const char* shellMenuOpenFolder;
    const char* shellMenuChangeWallpaper;
    const char* shellMenuResetWallpaper;
    const char* shellMenuImportIcons;
    const char* shellMenuRefreshIcons;

    // F9 Inspector
    const char* inspTitle;
    const char* inspSessionFmt;
    const char* inspConnected;
    const char* inspDisconnected;
    const char* inspLoaded;
    const char* inspNotInstalled;
    const char* inspRpFmt;
    const char* inspStreamFmt;
    const char* inspBypassRp;
    const char* inspToggleHdmi;
    const char* inspProbeTv;
    const char* inspProbeAll;
    const char* inspPowerOn;
    const char* inspPowerOff;
    const char* inspSavedProfileFmt;
    const char* inspClearProfile;
    const char* inspNoProfile;
    const char* inspUnlockTarget;
    const char* inspDumpRts;
    const char* inspColRes;
    const char* inspColFmt;
    const char* inspColState;
    const char* inspColBinds;
    const char* inspColScore;
    const char* inspColLock;
    const char* inspColProfile;
    const char* inspUnlock;
    const char* inspLock;
    const char* inspSave;

    // TestHost HUD
    const char* thTitle;
    const char* thStateFmt;
    const char* thChannelFmt;
    const char* thDaemonIpcFmt;
    const char* thDisplayFmt;
    const char* thDispVirtual;
    const char* thDispFallback;
    const char* thDispStandby;
    const char* thCaptureFmt;
    const char* thVramFmt;
    const char* thStreamingFmt;
    const char* thHdmiActive;
    const char* thPowerOn;
    const char* thPowerOff;
    const char* thReleaseCursor;
    const char* thTransitionFmt;
    const char* thRcasEnable;
    const char* thRcasSharpness;
    const char* thHdrOutput;
    const char* thVramTrim;
    const char* thLockCursorFallback;
    const char* thRequireVirtual;
    const char* thCoverTaskbar;
    const char* thLaunchDaemon;
    const char* thReconnectIpc;
    const char* thOpenWebUi;
    const char* thPromptTurnOn;
};

inline const UiStrings& Strings(UiLanguage lang) noexcept {
    static const std::array<UiStrings, static_cast<size_t>(UiLanguage::Count)> kTable = {{
        // 0: English (en)
        {
            "~g~[H]~s~ My PC Standby",
            "HDMI 2 / My PC Standby~n~~g~[Ctrl+F8]~s~ Turn On  ~b~[H]~s~ TV  ~r~[E]~s~ Turn Off",
            "~r~[Ctrl+F8]~s~ Turn Off  ~y~[Alt+F8]~s~ Free Roam~n~~r~[Ctrl+Alt+F8]~s~ Force Quit",
            "Standby (NO_SIGNAL)", "Booting (BOOTING)", "My PC Active (ACTIVE_PC)", "Shutting Down (SHUTTING_DOWN)", "Unknown",
            "Open Web Dashboard (localhost:", "Open Desktop Folder", "Hide Virtual Desktop / Release Cursor", "Exit Daemon",
            "SantosDesk Select Wallpaper", "⏻ Turn Off PC\n(Back to Game)", "SantosDesk  •  Isolated Virtual Desktop",
            "⏻ Turn Off PC (Back to Game)", "Delete Selected (Recycle Bin)", "Open Desktop Folder", "Change Wallpaper...",
            "Restore Default Wallpaper", "Import Windows Desktop Icons", "Refresh Icons",
            "SantosDesk GTA5E Inspector [F9]", "Session: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Connected", "Disconnected", "Loaded", "Not Installed",
            "RP: Indoors=%d  TVCh=%d  Seated=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Throttle=%d  Prewarm=%d  Adapter=%s",
            "Bypass RP Check", "Toggle HDMI2", "Probe tvscreen", "Probe ALL 512x256/512",
            "Power On [Ctrl+F8]", "Power Off [Ctrl+F8]",
            "Saved TV Profile: %ux%u  %s", "Clear Profile", "Saved TV Profile: (none - auto detecting)",
            "Unlock Target", "Dump RTs to Log",
            "Size", "Format", "State", "Binds", "Score", "Lock", "Profile", "Unlock", "Lock", "Save",
            "SantosDesk TestHost Control", "State: %s", "Channel: %s", "Daemon IPC: %s", "Display: %s",
            "Virtual Monitor (MttVDD)", "Fallback Monitor", "Standby",
            "Capture: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "HDMI 2 / PC Channel Active", "Power On TV [Ctrl+F8]", "Power Off TV [Ctrl+F8]",
            "Release Cursor (Ctrl+Alt+F8)", "Transitioning (%s)...",
            "FSR RCAS Sharpening", "RCAS Sharpness", "HDR10 Output (PQ)", "VRAM Trim on Boot",
            "Lock Cursor on Fallback", "Require Virtual Display (MttVDD)", "Cover Taskbar",
            "Launch Daemon", "Reconnect IPC", "Open Web Dashboard (:28500)",
            "[E / Ctrl+F8] Turn On My PC (HDMI 2 / PC)"
        },
        // 1: Français (fr)
        {
            "~g~[H]~s~ Veille Mon PC",
            "HDMI 2 / Veille Mon PC~n~~g~[Ctrl+F8]~s~ Allumer  ~b~[H]~s~ TV  ~r~[E]~s~ Éteindre",
            "~r~[Ctrl+F8]~s~ Éteindre  ~y~[Alt+F8]~s~ Mode libre~n~~r~[Ctrl+Alt+F8]~s~ Arrêt forcé",
            "Veille (NO_SIGNAL)", "Démarrage (BOOTING)", "Mon PC actif (ACTIVE_PC)", "Arrêt (SHUTTING_DOWN)", "Inconnu",
            "Ouvrir le panneau web (localhost:", "Ouvrir le dossier du bureau", "Masquer le bureau virtuel / Libérer le curseur", "Quitter le démon",
            "SantosDesk Choisir un fond d'écran", "⏻ Éteindre PC\n(Retour au jeu)", "SantosDesk  •  Bureau virtuel isolé",
            "⏻ Éteindre PC (Retour au jeu)", "Supprimer la sélection (Corbeille)", "Ouvrir le dossier du bureau", "Changer de fond d'écran...",
            "Fond d'écran par défaut", "Importer les icônes Windows", "Actualiser les icônes",
            "Inspecteur SantosDesk GTA5E [F9]", "Session : %s  |  IPC : %s  |  ScriptHookV : %s",
            "Connecté", "Déconnecté", "Chargé", "Non installé",
            "RP : Intérieur=%d  TV=%d  Assis=%d  HDMI2=%d  tvscreen=%d (id=%d)  En ligne=%d",
            "Streaming : Limite=%d  Préch=%d  Adaptateur=%s",
            "Ignorer RP", "Basculer HDMI2", "Sonder tvscreen", "Sonder 512x256/512",
            "Allumer [Ctrl+F8]", "Éteindre [Ctrl+F8]",
            "Profil TV : %ux%u  %s", "Effacer profil", "Profil TV : (aucun - détection auto)",
            "Déverrouiller cible", "Journaliser les RT",
            "Taille", "Format", "État", "Liaisons", "Score", "Verrou", "Profil", "Libérer", "Fixer", "Sauver",
            "Contrôle SantosDesk TestHost", "État : %s", "Canal : %s", "IPC démon : %s", "Écran : %s",
            "Écran virtuel (MttVDD)", "Écran de secours", "En veille",
            "Capture : %.1f fps  (%.2f ms)", "VRAM : %.0f / %.0f Mo", "Streaming : %s",
            "Canal HDMI 2 / PC actif", "Allumer la TV [Ctrl+F8]", "Éteindre la TV [Ctrl+F8]",
            "Libérer le curseur (Ctrl+Alt+F8)", "Transition (%s)...",
            "Netteté FSR RCAS", "Force RCAS", "Sortie HDR10 (PQ)", "Nettoyage VRAM au démarrage",
            "Confiner le curseur en secours", "Exiger un écran virtuel (MttVDD)", "Couvrir la barre des tâches",
            "Lancer le démon", "Reconnecter IPC", "Ouvrir le panneau web (:28500)",
            "[E / Ctrl+F8] Allumer Mon PC (HDMI 2 / PC)"
        },
        // 2: Deutsch (de)
        {
            "~g~[H]~s~ Mein PC Standby",
            "HDMI 2 / Mein PC Standby~n~~g~[Ctrl+F8]~s~ Einschalten  ~b~[H]~s~ TV  ~r~[E]~s~ Ausschalten",
            "~r~[Ctrl+F8]~s~ Ausschalten  ~y~[Alt+F8]~s~ Freies Spiel~n~~r~[Ctrl+Alt+F8]~s~ Not-Aus",
            "Standby (NO_SIGNAL)", "Startet (BOOTING)", "Mein PC aktiv (ACTIVE_PC)", "Fährt herunter (SHUTTING_DOWN)", "Unbekannt",
            "Web-Steuerung öffnen (localhost:", "Desktop-Ordner öffnen", "Virtuellen Desktop ausblenden / Maus freigeben", "Daemon beenden",
            "SantosDesk Hintergrundbild wählen", "⏻ PC aus\n(Zurück ins Spiel)", "SantosDesk  •  Isolierter virtueller Desktop",
            "⏻ PC ausschalten (Zurück ins Spiel)", "Auswahl löschen (Papierkorb)", "Desktop-Ordner öffnen", "Hintergrundbild ändern...",
            "Standard-Hintergrund", "Windows-Desktopsymbole importieren", "Symbole aktualisieren",
            "SantosDesk GTA5E Inspektor [F9]", "Sitzung: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Verbunden", "Getrennt", "Geladen", "Nicht installiert",
            "RP: Innen=%d  TV=%d  Sitzend=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Drossel=%d  Prewarm=%d  Adapter=%s",
            "RP umgehen", "HDMI2 umschalten", "tvscreen prüfen", "Alle 512x256/512 prüfen",
            "Einschalten [Ctrl+F8]", "Ausschalten [Ctrl+F8]",
            "Gespeichertes TV-Profil: %ux%u  %s", "Profil löschen", "TV-Profil: (keins - Auto-Erkennung)",
            "Ziel entsperren", "RTs ins Log",
            "Größe", "Format", "Status", "Binds", "Wert", "Sperre", "Profil", "Lösen", "Fixen", "Speichern",
            "SantosDesk TestHost Steuerung", "Status: %s", "Kanal: %s", "Daemon IPC: %s", "Anzeige: %s",
            "Virtueller Monitor (MttVDD)", "Fallback-Monitor", "Standby",
            "Aufnahme: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "HDMI 2 / PC-Kanal aktiv", "TV einschalten [Ctrl+F8]", "TV ausschalten [Ctrl+F8]",
            "Maus freigeben (Ctrl+Alt+F8)", "Wechselt (%s)...",
            "FSR RCAS Schärfen", "RCAS-Stärke", "HDR10-Ausgabe (PQ)", "VRAM-Trim beim Start",
            "Maus bei Fallback sperren", "Nur virtueller Monitor (MttVDD)", "Taskleiste verdecken",
            "Daemon starten", "IPC neu verbinden", "Web-Steuerung öffnen (:28500)",
            "[E / Ctrl+F8] Mein PC einschalten (HDMI 2 / PC)"
        },
        // 3: Italiano (it)
        {
            "~g~[H]~s~ Standby Mio PC",
            "HDMI 2 / Standby Mio PC~n~~g~[Ctrl+F8]~s~ Accendi  ~b~[H]~s~ TV  ~r~[E]~s~ Spegni",
            "~r~[Ctrl+F8]~s~ Spegni  ~y~[Alt+F8]~s~ Movimento libero~n~~r~[Ctrl+Alt+F8]~s~ Uscita forzata",
            "Standby (NO_SIGNAL)", "Avvio (BOOTING)", "Mio PC attivo (ACTIVE_PC)", "Spegnimento (SHUTTING_DOWN)", "Sconosciuto",
            "Apri pannello web (localhost:", "Apri cartella desktop", "Nascondi desktop virtuale / Rilascia cursore", "Esci dal demone",
            "SantosDesk Scegli sfondo", "⏻ Spegni PC\n(Torna al gioco)", "SantosDesk  •  Desktop virtuale isolato",
            "⏻ Spegni PC (Torna al gioco)", "Elimina selezionati (Cestino)", "Apri cartella desktop", "Cambia sfondo...",
            "Ripristina sfondo predefinito", "Importa icone desktop Windows", "Aggiorna icone",
            "Ispettore SantosDesk GTA5E [F9]", "Sessione: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Connesso", "Disconnesso", "Caricato", "Non installato",
            "RP: Interno=%d  TV=%d  Seduto=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Limite=%d  Prewarm=%d  Adattatore=%s",
            "Ignora RP", "Commuta HDMI2", "Sonda tvscreen", "Sonda 512x256/512",
            "Accendi [Ctrl+F8]", "Spegni [Ctrl+F8]",
            "Profilo TV salvato: %ux%u  %s", "Cancella profilo", "Profilo TV: (nessuno - rilevamento auto)",
            "Sblocca target", "Salva RT nel log",
            "Dim.", "Formato", "Stato", "Bind", "Punti", "Blocco", "Profilo", "Sblocca", "Blocca", "Salva",
            "Controllo SantosDesk TestHost", "Stato: %s", "Canale: %s", "IPC demone: %s", "Schermo: %s",
            "Monitor virtuale (MttVDD)", "Monitor fallback", "Standby",
            "Cattura: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "Canale HDMI 2 / PC attivo", "Accendi TV [Ctrl+F8]", "Spegni TV [Ctrl+F8]",
            "Rilascia cursore (Ctrl+Alt+F8)", "Transizione (%s)...",
            "Nitidezza FSR RCAS", "Intensità RCAS", "Uscita HDR10 (PQ)", "Pulizia VRAM all'avvio",
            "Blocca cursore su fallback", "Richiedi monitor virtuale (MttVDD)", "Copri barra delle applicazioni",
            "Avvia demone", "Riconnetti IPC", "Apri pannello web (:28500)",
            "[E / Ctrl+F8] Accendi Mio PC (HDMI 2 / PC)"
        },
        // 4: Español (es)
        {
            "~g~[H]~s~ En espera Mi PC",
            "HDMI 2 / En espera Mi PC~n~~g~[Ctrl+F8]~s~ Encender  ~b~[H]~s~ TV  ~r~[E]~s~ Apagar",
            "~r~[Ctrl+F8]~s~ Apagar  ~y~[Alt+F8]~s~ Modo libre~n~~r~[Ctrl+Alt+F8]~s~ Cierre forzado",
            "En espera (NO_SIGNAL)", "Iniciando (BOOTING)", "Mi PC activo (ACTIVE_PC)", "Apagando (SHUTTING_DOWN)", "Desconocido",
            "Abrir panel web (localhost:", "Abrir carpeta de escritorio", "Ocultar escritorio virtual / Liberar cursor", "Salir del demonio",
            "SantosDesk Elegir fondo", "⏻ Apagar PC\n(Volver al juego)", "SantosDesk  •  Escritorio virtual aislado",
            "⏻ Apagar PC (Volver al juego)", "Eliminar selección (Papelera)", "Abrir carpeta de escritorio", "Cambiar fondo...",
            "Restaurar fondo predeterminado", "Importar iconos de Windows", "Actualizar iconos",
            "Inspector SantosDesk GTA5E [F9]", "Sesión: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Conectado", "Desconectado", "Cargado", "No instalado",
            "RP: Interior=%d  TV=%d  Sentado=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Límite=%d  Prewarm=%d  Adaptador=%s",
            "Omitir RP", "Cambiar HDMI2", "Sondear tvscreen", "Sondear 512x256/512",
            "Encender [Ctrl+F8]", "Apagar [Ctrl+F8]",
            "Perfil TV guardado: %ux%u  %s", "Borrar perfil", "Perfil TV: (ninguno - detección auto)",
            "Desbloquear", "Volcar RT al log",
            "Tamaño", "Formato", "Estado", "Binds", "Puntos", "Fijar", "Perfil", "Soltar", "Fijar", "Guardar",
            "Control SantosDesk TestHost", "Estado: %s", "Canal: %s", "IPC demonio: %s", "Pantalla: %s",
            "Monitor virtual (MttVDD)", "Monitor alternativo", "En espera",
            "Captura: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "Canal HDMI 2 / PC activo", "Encender TV [Ctrl+F8]", "Apagar TV [Ctrl+F8]",
            "Liberar cursor (Ctrl+Alt+F8)", "Cambiando (%s)...",
            "Nitidez FSR RCAS", "Nivel RCAS", "Salida HDR10 (PQ)", "Limpiar VRAM al iniciar",
            "Bloquear cursor en respaldo", "Exigir monitor virtual (MttVDD)", "Cubrir barra de tareas",
            "Iniciar demonio", "Reconectar IPC", "Abrir panel web (:28500)",
            "[E / Ctrl+F8] Encender Mi PC (HDMI 2 / PC)"
        },
        // 5: Português (BR) (pt-BR)
        {
            "~g~[H]~s~ Espera Meu PC",
            "HDMI 2 / Espera Meu PC~n~~g~[Ctrl+F8]~s~ Ligar  ~b~[H]~s~ TV  ~r~[E]~s~ Desligar",
            "~r~[Ctrl+F8]~s~ Desligar  ~y~[Alt+F8]~s~ Modo livre~n~~r~[Ctrl+Alt+F8]~s~ Forçar saída",
            "Espera (NO_SIGNAL)", "Iniciando (BOOTING)", "Meu PC ativo (ACTIVE_PC)", "Desligando (SHUTTING_DOWN)", "Desconhecido",
            "Abrir painel web (localhost:", "Abrir pasta da área de trabalho", "Ocultar área de trabalho virtual / Liberar cursor", "Sair do daemon",
            "SantosDesk Escolher papel de parede", "⏻ Desligar PC\n(Voltar ao jogo)", "SantosDesk  •  Área de trabalho virtual isolada",
            "⏻ Desligar PC (Voltar ao jogo)", "Excluir selecionados (Lixeira)", "Abrir pasta da área de trabalho", "Alterar papel de parede...",
            "Restaurar papel de parede padrão", "Importar ícones do Windows", "Atualizar ícones",
            "Inspetor SantosDesk GTA5E [F9]", "Sessão: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Conectado", "Desconectado", "Carregado", "Não instalado",
            "RP: Interior=%d  TV=%d  Sentado=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Limite=%d  Prewarm=%d  Adaptador=%s",
            "Ignorar RP", "Alternar HDMI2", "Sondar tvscreen", "Sondar 512x256/512",
            "Ligar [Ctrl+F8]", "Desligar [Ctrl+F8]",
            "Perfil TV salvo: %ux%u  %s", "Limpar perfil", "Perfil TV: (nenhum - detecção auto)",
            "Desbloquear alvo", "Gravar RTs no log",
            "Tamanho", "Formato", "Estado", "Binds", "Pontos", "Fixar", "Perfil", "Soltar", "Fixar", "Salvar",
            "Controle SantosDesk TestHost", "Estado: %s", "Canal: %s", "IPC daemon: %s", "Tela: %s",
            "Monitor virtual (MttVDD)", "Monitor reserva", "Em espera",
            "Captura: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "Canal HDMI 2 / PC ativo", "Ligar TV [Ctrl+F8]", "Desligar TV [Ctrl+F8]",
            "Liberar cursor (Ctrl+Alt+F8)", "Alternando (%s)...",
            "Nitidez FSR RCAS", "Nível RCAS", "Saída HDR10 (PQ)", "Limpar VRAM ao iniciar",
            "Travar cursor no reserva", "Exigir monitor virtual (MttVDD)", "Cobrir barra de tarefas",
            "Iniciar daemon", "Reconectar IPC", "Abrir painel web (:28500)",
            "[E / Ctrl+F8] Ligar Meu PC (HDMI 2 / PC)"
        },
        // 6: Polski (pl)
        {
            "~g~[H]~s~ Czuwanie Mój PC",
            "HDMI 2 / Czuwanie Mój PC~n~~g~[Ctrl+F8]~s~ Włącz  ~b~[H]~s~ TV  ~r~[E]~s~ Wyłącz",
            "~r~[Ctrl+F8]~s~ Wyłącz  ~y~[Alt+F8]~s~ Swobodny ruch~n~~r~[Ctrl+Alt+F8]~s~ Wymuś wyjście",
            "Czuwanie (NO_SIGNAL)", "Uruchamianie (BOOTING)", "Mój PC aktywny (ACTIVE_PC)", "Wyłączanie (SHUTTING_DOWN)", "Nieznany",
            "Otwórz panel WWW (localhost:", "Otwórz folder pulpitu", "Ukryj wirtualny pulpit / Zwolnij kursor", "Zakończ demona",
            "SantosDesk Wybierz tapetę", "⏻ Wyłącz PC\n(Powrót do gry)", "SantosDesk  •  Izolowany wirtualny pulpit",
            "⏻ Wyłącz PC (Powrót do gry)", "Usuń zaznaczone (Kosz)", "Otwórz folder pulpitu", "Zmień tapetę...",
            "Przywróć domyślną tapetę", "Importuj ikony pulpitu Windows", "Odśwież ikony",
            "Inspektor SantosDesk GTA5E [F9]", "Sesja: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Połączono", "Rozłączono", "Załadowano", "Brak",
            "RP: Wnętrze=%d  TV=%d  Siedzi=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Limit=%d  Prewarm=%d  Adapter=%s",
            "Pomiń RP", "Przełącz HDMI2", "Sonduj tvscreen", "Sonduj 512x256/512",
            "Włącz [Ctrl+F8]", "Wyłącz [Ctrl+F8]",
            "Zapisany profil TV: %ux%u  %s", "Usuń profil", "Profil TV: (brak - autowykrywanie)",
            "Odblokuj cel", "Zapisz RT do logu",
            "Rozmiar", "Format", "Stan", "Binds", "Wynik", "Blokada", "Profil", "Zwolnij", "Zablokuj", "Zapisz",
            "Sterowanie SantosDesk TestHost", "Stan: %s", "Kanał: %s", "IPC demona: %s", "Ekran: %s",
            "Monitor wirtualny (MttVDD)", "Monitor zapasowy", "Czuwanie",
            "Przechwytywanie: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "Kanał HDMI 2 / PC aktywny", "Włącz TV [Ctrl+F8]", "Wyłącz TV [Ctrl+F8]",
            "Zwolnij kursor (Ctrl+Alt+F8)", "Przełączanie (%s)...",
            "Wyostrzanie FSR RCAS", "Siła RCAS", "Wyjście HDR10 (PQ)", "Czyszczenie VRAM przy starcie",
            "Blokuj kursor w trybie zapasowym", "Wymagaj monitora wirtualnego (MttVDD)", "Zakryj pasek zadań",
            "Uruchom demona", "Połącz ponownie IPC", "Otwórz panel WWW (:28500)",
            "[E / Ctrl+F8] Włącz Mój PC (HDMI 2 / PC)"
        },
        // 7: Русский (ru)
        {
            "~g~[H]~s~ Ожидание Мой ПК",
            "HDMI 2 / Ожидание Мой ПК~n~~g~[Ctrl+F8]~s~ Включить  ~b~[H]~s~ ТВ  ~r~[E]~s~ Выключить",
            "~r~[Ctrl+F8]~s~ Выключить  ~y~[Alt+F8]~s~ Свободный режим~n~~r~[Ctrl+Alt+F8]~s~ Сброс",
            "Ожидание (NO_SIGNAL)", "Загрузка (BOOTING)", "Мой ПК активен (ACTIVE_PC)", "Выключение (SHUTTING_DOWN)", "Неизвестно",
            "Открыть веб-панель (localhost:", "Открыть папку рабочего стола", "Скрыть вирт. стол / Освободить курсор", "Выход из демона",
            "SantosDesk Выбор обоев", "⏻ Выкл. ПК\n(В игру)", "SantosDesk  •  Изолированный рабочий стол",
            "⏻ Выключить ПК (В игру)", "Удалить выбранное (Корзина)", "Открыть папку рабочего стола", "Сменить обои...",
            "Сбросить обои по умолчанию", "Импорт значков Windows", "Обновить значки",
            "Инспектор SantosDesk GTA5E [F9]", "Сессия: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Подключено", "Отключено", "Загружен", "Не установлен",
            "RP: Внутри=%d  ТВ=%d  Сидит=%d  HDMI2=%d  tvscreen=%d (id=%d)  Онлайн=%d",
            "Стриминг: Огр=%d  Прогрев=%d  Адаптер=%s",
            "Обход RP", "Перекл. HDMI2", "Проба tvscreen", "Проба 512x256/512",
            "Включить [Ctrl+F8]", "Выключить [Ctrl+F8]",
            "Профиль ТВ: %ux%u  %s", "Очистить профиль", "Профиль ТВ: (нет - автопоиск)",
            "Снять фиксацию", "Выгрузить RT в лог",
            "Размер", "Формат", "Статус", "Привяз.", "Балл", "Фикс.", "Профиль", "Снять", "Фикс.", "Сохр.",
            "Управление SantosDesk TestHost", "Статус: %s", "Канал: %s", "IPC демона: %s", "Экран: %s",
            "Вирт. монитор (MttVDD)", "Резервный монитор", "Ожидание",
            "Захват: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f МБ", "Стриминг: %s",
            "Канал HDMI 2 / ПК активен", "Включить ТВ [Ctrl+F8]", "Выключить ТВ [Ctrl+F8]",
            "Освободить курсор (Ctrl+Alt+F8)", "Переход (%s)...",
            "Резкость FSR RCAS", "Сила RCAS", "Вывод HDR10 (PQ)", "Очистка VRAM при запуске",
            "Фиксировать курсор (резерв)", "Только вирт. монитор (MttVDD)", "Закрывать панель задач",
            "Запустить демон", "Переподкл. IPC", "Открыть веб-панель (:28500)",
            "[E / Ctrl+F8] Включить Мой ПК (HDMI 2 / PC)"
        },
        // 8: 한국어 (ko)
        {
            "~g~[H]~s~ 내 PC 대기화면",
            "HDMI 2 / 내 PC 대기화면~n~~g~[Ctrl+F8]~s~ 켜기  ~b~[H]~s~ TV  ~r~[E]~s~ 끄기",
            "~r~[Ctrl+F8]~s~ 끄기  ~y~[Alt+F8]~s~ 자유 이동~n~~r~[Ctrl+Alt+F8]~s~ 강제 종료",
            "대기 (NO_SIGNAL)", "부팅 중 (BOOTING)", "내 PC 활성 (ACTIVE_PC)", "종료 중 (SHUTTING_DOWN)", "알 수 없음",
            "웹 제어판 열기 (localhost:", "바탕화면 폴더 열기", "가상 바탕화면 숨기기 / 커서 해제", "데몬 종료",
            "SantosDesk 배경화면 선택", "⏻ PC 끄기\n(게임 복귀)", "SantosDesk  •  독립 가상 바탕화면",
            "⏻ PC 끄기 (게임 복귀)", "선택 항목 삭제 (휴지통)", "바탕화면 폴더 열기", "배경화면 변경...",
            "기본 배경화면으로 복원", "기존 바탕화면 아이콘 가져오기", "아이콘 새로고침",
            "SantosDesk GTA5E 인스펙터 [F9]", "세션: %s  |  IPC: %s  |  ScriptHookV: %s",
            "연결됨", "연결 끊김", "로드됨", "미설치",
            "RP 상태: 실내=%d  TV채널=%d  착석=%d  HDMI2=%d  tvscreen=%d (id=%d)  온라인=%d",
            "스트리밍: 스로틀=%d  프리웜=%d  어댑터=%s",
            "RP 조건 우회", "HDMI2 전환", "tvscreen 프로브", "512x256/512 전체 프로브",
            "전원 켜기 [Ctrl+F8]", "전원 끄기 [Ctrl+F8]",
            "저장된 TV 프로필: %ux%u  %s", "프로필 삭제", "저장된 TV 프로필: (없음 - 자동 탐지 중)",
            "타겟 고정 해제", "후보 RT 로그 출력",
            "해상도", "포맷", "상태", "바인딩", "점수", "고정", "프로필", "해제", "고정", "저장",
            "SantosDesk TestHost 제어", "상태: %s", "채널: %s", "데몬 IPC: %s", "디스플레이: %s",
            "가상 모니터 (MttVDD)", "폴백 모니터", "대기 중",
            "캡처: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "스트리밍: %s",
            "HDMI 2 / PC 채널 활성", "TV 전원 켜기 [Ctrl+F8]", "TV 전원 끄기 [Ctrl+F8]",
            "커서 해제 (Ctrl+Alt+F8)", "전환 중 (%s)...",
            "FSR RCAS 선명화", "RCAS 선명도", "HDR10 출력 (PQ)", "부팅 시 VRAM 정리",
            "폴백 시 커서 가두기", "가상 모니터 전용 강제 (MttVDD)", "작업표시줄 덮기",
            "데몬 실행", "IPC 재연결", "웹 제어판 열기 (:28500)",
            "[E / Ctrl+F8] 내 PC 켜기 (HDMI 2 / PC)"
        },
        // 9: 繁體中文 (zh-TW)
        {
            "~g~[H]~s~ 我的電腦待機",
            "HDMI 2 / 我的電腦待機~n~~g~[Ctrl+F8]~s~ 開啟  ~b~[H]~s~ 電視  ~r~[E]~s~ 關閉",
            "~r~[Ctrl+F8]~s~ 關閉  ~y~[Alt+F8]~s~ 自由移動~n~~r~[Ctrl+Alt+F8]~s~ 強制結束",
            "待機 (NO_SIGNAL)", "開機中 (BOOTING)", "我的電腦使用中 (ACTIVE_PC)", "關機中 (SHUTTING_DOWN)", "未知",
            "開啟網頁控制台 (localhost:", "開啟桌面資料夾", "隱藏虛擬桌面 / 釋放游標", "結束背景程式",
            "SantosDesk 選擇桌布", "⏻ 關閉電腦\n(返回遊戲)", "SantosDesk  •  獨立虛擬桌面",
            "⏻ 關閉電腦 (返回遊戲)", "刪除選取項目 (資源回收筒)", "開啟桌面資料夾", "變更桌布...",
            "還原預設桌布", "匯入 Windows 桌面圖示", "重新整理圖示",
            "SantosDesk GTA5E 檢查器 [F9]", "工作階段: %s  |  IPC: %s  |  ScriptHookV: %s",
            "已連線", "已斷線", "已載入", "未安裝",
            "RP: 室內=%d  頻道=%d  就座=%d  HDMI2=%d  tvscreen=%d (id=%d)  線上=%d",
            "串流: 節流=%d  預熱=%d  介面卡=%s",
            "略過 RP 條件", "切換 HDMI2", "偵測 tvscreen", "偵測 512x256/512",
            "開啟電源 [Ctrl+F8]", "關閉電源 [Ctrl+F8]",
            "已儲存 TV 設定檔: %ux%u  %s", "清除設定檔", "已儲存 TV 設定檔: (無 - 自動偵測中)",
            "解除鎖定", "輸出 RT 記錄",
            "解析度", "格式", "狀態", "綁定", "分數", "鎖定", "設定檔", "解除", "鎖定", "儲存",
            "SantosDesk TestHost 控制", "狀態: %s", "頻道: %s", "背景程式 IPC: %s", "顯示器: %s",
            "虛擬螢幕 (MttVDD)", "備用螢幕", "待機中",
            "擷取: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "串流: %s",
            "HDMI 2 / PC 頻道啟用", "開啟電視 [Ctrl+F8]", "關閉電視 [Ctrl+F8]",
            "釋放游標 (Ctrl+Alt+F8)", "切換中 (%s)...",
            "FSR RCAS 銳化", "RCAS 銳利度", "HDR10 輸出 (PQ)", "開機時清理 VRAM",
            "備用模式鎖定游標", "僅限虛擬螢幕 (MttVDD)", "覆蓋工作列",
            "啟動背景程式", "重新連線 IPC", "開啟網頁控制台 (:28500)",
            "[E / Ctrl+F8] 開啟我的電腦 (HDMI 2 / PC)"
        },
        // 10: 日本語 (ja)
        {
            "~g~[H]~s~ マイPC 待機画面",
            "HDMI 2 / マイPC 待機画面~n~~g~[Ctrl+F8]~s~ 起動  ~b~[H]~s~ TV  ~r~[E]~s~ 消す",
            "~r~[Ctrl+F8]~s~ 終了  ~y~[Alt+F8]~s~ 自由移動~n~~r~[Ctrl+Alt+F8]~s~ 強制終了",
            "待機 (NO_SIGNAL)", "起動中 (BOOTING)", "マイPC 使用中 (ACTIVE_PC)", "終了中 (SHUTTING_DOWN)", "不明",
            "Webパネルを開く (localhost:", "デスクトップフォルダを開く", "仮想デスクトップを隠す / カーソル解除", "デーモン終了",
            "SantosDesk 壁紙を選択", "⏻ PC終了\n(ゲームへ戻る)", "SantosDesk  •  独立仮想デスクトップ",
            "⏻ PC終了 (ゲームへ戻る)", "選択項目を削除 (ごみ箱)", "デスクトップフォルダを開く", "壁紙を変更...",
            "デフォルト壁紙に戻す", "Windowsデスクトップアイコンを取込", "アイコン更新",
            "SantosDesk GTA5E インスペクター [F9]", "セッション: %s  |  IPC: %s  |  ScriptHookV: %s",
            "接続済み", "未接続", "読込済み", "未導入",
            "RP: 室内=%d  TV=%d  着席=%d  HDMI2=%d  tvscreen=%d (id=%d)  オンライン=%d",
            "ストリーミング: 制限=%d  予熱=%d  アダプター=%s",
            "RP条件バイパス", "HDMI2切替", "tvscreen探査", "512x256/512全探査",
            "電源オン [Ctrl+F8]", "電源オフ [Ctrl+F8]",
            "保存済みTVプロファイル: %ux%u  %s", "プロファイル削除", "保存済みTVプロファイル: (なし - 自動検出中)",
            "固定解除", "RTログ出力",
            "解像度", "形式", "状態", "バインド", "スコア", "固定", "保存", "解除", "固定", "保存",
            "SantosDesk TestHost 制御", "状態: %s", "チャンネル: %s", "デーモンIPC: %s", "ディスプレイ: %s",
            "仮想モニター (MttVDD)", "フォールバック", "待機中",
            "キャプチャ: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "ストリーミング: %s",
            "HDMI 2 / PC チャンネル有効", "TV電源オン [Ctrl+F8]", "TV電源オフ [Ctrl+F8]",
            "カーソル解除 (Ctrl+Alt+F8)", "切替中 (%s)...",
            "FSR RCAS シャープ化", "RCAS 強度", "HDR10 出力 (PQ)", "起動時 VRAM 解放",
            "フォールバック時カーソル固定", "仮想モニター専用強制 (MttVDD)", "タスクバーを覆う",
            "デーモン起動", "IPC再接続", "Webパネルを開く (:28500)",
            "[E / Ctrl+F8] マイPCを起動 (HDMI 2 / PC)"
        },
        // 11: Español (MX) (es-MX)
        {
            "~g~[H]~s~ En espera Mi PC",
            "HDMI 2 / En espera Mi PC~n~~g~[Ctrl+F8]~s~ Prender  ~b~[H]~s~ TV  ~r~[E]~s~ Apagar",
            "~r~[Ctrl+F8]~s~ Apagar  ~y~[Alt+F8]~s~ Modo libre~n~~r~[Ctrl+Alt+F8]~s~ Salida forzada",
            "En espera (NO_SIGNAL)", "Iniciando (BOOTING)", "Mi PC activo (ACTIVE_PC)", "Apagando (SHUTTING_DOWN)", "Desconocido",
            "Abrir panel web (localhost:", "Abrir carpeta del escritorio", "Ocultar escritorio virtual / Liberar cursor", "Salir del demonio",
            "SantosDesk Elegir fondo", "⏻ Apagar PC\n(Volver al juego)", "SantosDesk  •  Escritorio virtual aislado",
            "⏻ Apagar PC (Volver al juego)", "Eliminar selección (Papelera)", "Abrir carpeta del escritorio", "Cambiar fondo...",
            "Restaurar fondo predeterminado", "Importar íconos de Windows", "Actualizar íconos",
            "Inspector SantosDesk GTA5E [F9]", "Sesión: %s  |  IPC: %s  |  ScriptHookV: %s",
            "Conectado", "Desconectado", "Cargado", "No instalado",
            "RP: Interior=%d  TV=%d  Sentado=%d  HDMI2=%d  tvscreen=%d (id=%d)  Online=%d",
            "Streaming: Límite=%d  Prewarm=%d  Adaptador=%s",
            "Omitir RP", "Cambiar HDMI2", "Sondear tvscreen", "Sondear 512x256/512",
            "Prender [Ctrl+F8]", "Apagar [Ctrl+F8]",
            "Perfil TV guardado: %ux%u  %s", "Borrar perfil", "Perfil TV: (ninguno - detección auto)",
            "Desbloquear", "Volcar RT al log",
            "Tamaño", "Formato", "Estado", "Binds", "Puntos", "Fijar", "Perfil", "Soltar", "Fijar", "Guardar",
            "Control SantosDesk TestHost", "Estado: %s", "Canal: %s", "IPC demonio: %s", "Pantalla: %s",
            "Monitor virtual (MttVDD)", "Monitor de respaldo", "En espera",
            "Captura: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "Streaming: %s",
            "Canal HDMI 2 / PC activo", "Prender TV [Ctrl+F8]", "Apagar TV [Ctrl+F8]",
            "Liberar cursor (Ctrl+Alt+F8)", "Cambiando (%s)...",
            "Nitidez FSR RCAS", "Nivel RCAS", "Salida HDR10 (PQ)", "Limpiar VRAM al iniciar",
            "Bloquear cursor en respaldo", "Exigir monitor virtual (MttVDD)", "Cubrir barra de tareas",
            "Iniciar demonio", "Reconectar IPC", "Abrir panel web (:28500)",
            "[E / Ctrl+F8] Prender Mi PC (HDMI 2 / PC)"
        },
        // 12: 简体中文 (zh-CN)
        {
            "~g~[H]~s~ 我的电脑待机",
            "HDMI 2 / 我的电脑待机~n~~g~[Ctrl+F8]~s~ 开机  ~b~[H]~s~ 电视  ~r~[E]~s~ 关闭",
            "~r~[Ctrl+F8]~s~ 关闭  ~y~[Alt+F8]~s~ 自由移动~n~~r~[Ctrl+Alt+F8]~s~ 强制退出",
            "待机 (NO_SIGNAL)", "开机中 (BOOTING)", "我的电脑运行中 (ACTIVE_PC)", "关机中 (SHUTTING_DOWN)", "未知",
            "打开网页控制面板 (localhost:", "打开桌面文件夹", "隐藏虚拟桌面 / 释放光标", "退出守护进程",
            "SantosDesk 选择壁纸", "⏻ 关闭电脑\n(返回游戏)", "SantosDesk  •  独立虚拟桌面",
            "⏻ 关闭电脑 (返回游戏)", "删除所选项 (回收站)", "打开桌面文件夹", "更改壁纸...",
            "恢复默认壁纸", "导入 Windows 桌面图标", "刷新图标",
            "SantosDesk GTA5E 检查器 [F9]", "会话: %s  |  IPC: %s  |  ScriptHookV: %s",
            "已连接", "已断开", "已加载", "未安装",
            "RP: 室内=%d  频道=%d  就座=%d  HDMI2=%d  tvscreen=%d (id=%d)  在线=%d",
            "流式加载: 节流=%d  预热=%d  适配器=%s",
            "跳过 RP 条件", "切换 HDMI2", "探测 tvscreen", "探测 512x256/512",
            "开机 [Ctrl+F8]", "关机 [Ctrl+F8]",
            "已保存 TV 配置: %ux%u  %s", "清除配置", "已保存 TV 配置: (无 - 自动检测中)",
            "取消锁定", "输出 RT 日志",
            "分辨率", "格式", "状态", "绑定", "评分", "锁定", "配置", "解锁", "锁定", "保存",
            "SantosDesk TestHost 控制", "状态: %s", "频道: %s", "守护进程 IPC: %s", "显示器: %s",
            "虚拟显示器 (MttVDD)", "备用显示器", "待机中",
            "捕获: %.1f fps  (%.2f ms)", "VRAM: %.0f / %.0f MB", "流式加载: %s",
            "HDMI 2 / PC 频道启用", "打开电视 [Ctrl+F8]", "关闭电视 [Ctrl+F8]",
            "释放光标 (Ctrl+Alt+F8)", "切换中 (%s)...",
            "FSR RCAS 锐化", "RCAS 锐度", "HDR10 输出 (PQ)", "启动时清理 VRAM",
            "备用模式锁定光标", "仅允许虚拟显示器 (MttVDD)", "覆盖任务栏",
            "启动守护进程", "重连 IPC", "打开网页控制面板 (:28500)",
            "[E / Ctrl+F8] 打开我的电脑 (HDMI 2 / PC)"
        }
    }};

    const size_t idx = static_cast<size_t>(lang);
    return kTable[idx < kTable.size() ? idx : 0];
}

inline const char* SessionStateLabel(SessionState state, UiLanguage lang) noexcept {
    const auto& s = Strings(lang);
    switch (state) {
        case SessionState::NoSignal:     return s.stateNoSignal;
        case SessionState::Booting:      return s.stateBooting;
        case SessionState::ActivePc:     return s.stateActivePc;
        case SessionState::ShuttingDown: return s.stateShuttingDown;
        default:                         return s.stateUnknown;
    }
}

} // namespace santos::i18n
