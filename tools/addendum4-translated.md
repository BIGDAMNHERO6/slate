# Slate — Translation Addendum 4 (reviewed, 10 languages)

For Claude: Apply these strings by **ID** to the existing localization master plus addenda 2 and 3. **Replace** existing values when an ID already exists; add missing IDs. This file is an incremental addendum, not a standalone complete string catalog.

## Rules

- Supported locales: `en`, `es`, `pt-BR`, `fr`, `ja`, `zh-CN`, `ko`, `ru`, `de`, `it`.
- Preserve `{net}`, `{version}` and all other placeholders exactly; translate only surrounding words.
- Never translate `Slate`, `made by Sam`, `GPL-3.0`, or the Windows release name `Windows 10 (October 2018 Update)`.
- Use sentence case and a Unicode ellipsis `…` where shown.
- The Appearance setting affects the app UI. The tablet drawing surface always remains dark.
- `about.description` is **not repeated here**. Use the complete approved translations already in `slate-about-10-languages.md` under the same ID; do not replace them with the truncated source excerpt.

## New name in existing strings

| ID | Context | en | es | pt-BR | fr | ja | zh-CN | ko | ru | de | it |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `win.title` | PC window title | Slate | Slate | Slate | Slate | Slate | Slate | Slate | Slate | Slate | Slate |
| `linux.title` | Linux PC window title | Slate (beta) | Slate (beta) | Slate (beta) | Slate (bêta) | Slate (ベータ版) | Slate（测试版） | Slate (베타) | Slate (бета) | Slate (Beta) | Slate (beta) |
| `tray.tip.connected` | Tray icon tooltip | Slate: connected ({net}) | Slate: conectado ({net}) | Slate: conectado ({net}) | Slate : connecté ({net}) | Slate: 接続済み（{net}） | Slate：已连接（{net}） | Slate: 연결됨 ({net}) | Slate: подключено ({net}) | Slate: verbunden ({net}) | Slate: connesso ({net}) |
| `tray.tip.waiting` | Tray icon tooltip | Slate: waiting for tablet | Slate: esperando a la tableta | Slate: aguardando o tablet | Slate : en attente de la tablette | Slate: タブレットを待機中 | Slate：正在等待平板电脑 | Slate: 태블릿 연결 대기 중 | Slate: ожидание планшета | Slate: wartet auf Tablet | Slate: in attesa del tablet |
| `tray.tip.reconnecting` | Tray icon tooltip | Slate: reconnecting… | Slate: reconectando… | Slate: reconectando… | Slate : reconnexion… | Slate: 再接続中… | Slate：正在重新连接… | Slate: 다시 연결하는 중… | Slate: переподключение… | Slate: Verbindung wird wiederhergestellt… | Slate: riconnessione… |
| `err.oldwindows` | Error on older Windows | Slate requires Windows 10 (October 2018 Update) or later for pen input. | Slate necesita Windows 10 (October 2018 Update) o posterior para usar el lápiz. | O Slate precisa do Windows 10 (October 2018 Update) ou posterior para usar a caneta. | Slate nécessite Windows 10 (October 2018 Update) ou une version ultérieure pour utiliser le stylet. | ペン入力には Windows 10 (October 2018 Update) 以降が必要です。 | Slate 需要 Windows 10 (October 2018 Update) 或更高版本才能使用手写笔输入。 | 펜 입력을 사용하려면 Windows 10 (October 2018 Update) 이상이 필요합니다. | Для ввода пером Slate требуется Windows 10 (October 2018 Update) или новее. | Für die Stifteingabe benötigt Slate Windows 10 (October 2018 Update) oder neuer. | Per usare la penna, Slate richiede Windows 10 (October 2018 Update) o versioni successive. |
| `err.adbmissing` | Error, PC app | A file needed for USB connections is missing. Reinstall Slate. | Falta un archivo necesario para conectarse por USB. Reinstala Slate. | Falta um arquivo necessário para a conexão USB. Reinstale o Slate. | Un fichier nécessaire aux connexions USB est manquant. Réinstallez Slate. | USB 接続に必要なファイルがありません。Slate を再インストールしてください。 | 缺少 USB 连接所需的文件。请重新安装 Slate。 | USB 연결에 필요한 파일이 없습니다. Slate를 다시 설치하세요. | Отсутствует файл, необходимый для подключения по USB. Переустановите Slate. | Eine für USB-Verbindungen benötigte Datei fehlt. Installiere Slate erneut. | Manca un file necessario per la connessione USB. Reinstalla Slate. |
| `set.footer.about` | Tablet settings footer | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 | Slate {version} · made by Sam · GPL-3.0 |

## About

| ID | Context | en | es | pt-BR | fr | ja | zh-CN | ko | ru | de | it |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `about.title` | About page heading | About Slate | Acerca de Slate | Sobre o Slate | À propos de Slate | Slate について | 关于 Slate | Slate 정보 | О Slate | Über Slate | Informazioni su Slate |
| `about.tagline` | Under app name | A simpler way to draw | Una forma más sencilla de dibujar | Um jeito mais simples de desenhar | Une façon plus simple de dessiner | もっとシンプルに描こう | 让绘画更简单 | 더 간편하게 그리는 방법 | Рисовать стало проще | Einfacher zeichnen | Un modo più semplice di disegnare |

## Appearance

| ID | Context | en | es | pt-BR | fr | ja | zh-CN | ko | ru | de | it |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `set.appearance.label` | Setting name | Appearance | Apariencia | Aparência | Apparence | 外観 | 外观 | 테마 | Оформление | Darstellung | Aspetto |
| `set.appearance.system` | Follow system setting | System | Sistema | Sistema | Système | システム設定 | 跟随系统 | 시스템 설정 | Как в системе | System | Sistema |
| `set.appearance.light` | Theme option | Light | Claro | Claro | Clair | ライト | 浅色 | 라이트 | Светлая | Hell | Chiaro |
| `set.appearance.dark` | Theme option | Dark | Oscuro | Escuro | Sombre | ダーク | 深色 | 다크 | Тёмная | Dunkel | Scuro |
| `set.appearance.hint` | Tablet-only hint | System follows the tablet’s light or dark setting. The drawing surface always stays dark. | Sistema usa el tema claro u oscuro de la tableta. La superficie de dibujo siempre permanece oscura. | Sistema segue o tema claro ou escuro do tablet. A área de desenho permanece sempre escura. | Système suit le thème clair ou sombre de la tablette. La surface de dessin reste toujours sombre. | 「システム設定」はタブレットのライト／ダーク設定に従います。描画エリアは常に暗いままです。 | “跟随系统”会采用平板电脑的浅色或深色设置。绘画区域始终保持深色。 | 시스템 설정을 선택하면 태블릿의 라이트 또는 다크 모드를 따릅니다. 그리기 영역은 항상 어둡게 유지됩니다. | Режим «Как в системе» следует настройкам светлой или тёмной темы планшета. Область рисования всегда остаётся тёмной. | „System“ übernimmt den hellen oder dunklen Modus des Tablets. Die Zeichenfläche bleibt immer dunkel. | Sistema segue il tema chiaro o scuro del tablet. L’area di disegno rimane sempre scura. |

## Pen settings

| ID | Context | en | es | pt-BR | fr | ja | zh-CN | ko | ru | de | it |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `pset.curve.hint` | Under pressure curve | Click the curve to add a point. Drag a point off the graph to remove it. | Haz clic en la curva para añadir un punto. Arrástralo fuera del gráfico para eliminarlo. | Clique na curva para adicionar um ponto. Arraste um ponto para fora do gráfico para removê-lo. | Cliquez sur la courbe pour ajouter un point. Faites glisser un point hors du graphique pour le supprimer. | 曲線をクリックすると点を追加できます。点をグラフの外へドラッグすると削除できます。 | 点击曲线可添加控制点。将控制点拖出图表即可删除。 | 곡선을 클릭하면 점이 추가됩니다. 점을 그래프 밖으로 끌면 삭제됩니다. | Нажмите на кривую, чтобы добавить точку. Перетащите точку за пределы графика, чтобы удалить её. | Klicke auf die Kurve, um einen Punkt hinzuzufügen. Ziehe einen Punkt aus dem Diagramm, um ihn zu entfernen. | Fai clic sulla curva per aggiungere un punto. Trascinalo fuori dal grafico per rimuoverlo. |
| `pset.add.has` | Already has profile | Has settings | Ya tiene ajustes | Já tem configurações | Déjà configurée | 設定あり | 已有设置 | 설정 있음 | Есть настройки | Bereits eingerichtet | Già configurata |
| `sc.keys.press` | Waiting for keypress | Press the keys… | Pulsa las teclas… | Pressione as teclas… | Appuyez sur les touches… | キーを押してください… | 请按下按键… | 키를 누르세요… | Нажмите клавиши… | Drücke die Tasten… | Premi i tasti… |

## Existing About description

| ID | Action |
|---|---|
| `about.description` | Keep the full 10-language translation from `slate-about-10-languages.md`. Do not use the abbreviated English excerpt in the addendum as the actual string. |

## Removed IDs

- `icon.number1`
- `icon.number2`
- `icon.number3`
- `pset.add.empty`

## QA / implementation checks

- **Rename:** Search all remaining user-facing content for the old working title `Tablet Project`, including notifications and platform-specific strings; replace it where appropriate.
- **Placeholders:** `{net}` must resolve to the localized `net.usb` or `net.wifi` value.
- **Existing translations:** Keep the existing three-paragraph About copy and do not add a second competing `about.description`.
- **Button layout:** Test longer German, French, Russian and Portuguese strings for clipping.
- **Platform terminology:** Confirm that the translated settings names and displayed Windows version name match the actual UI and are understandable to users.
- **Localization status:** These are editorially prepared translations, not native-speaker-certified translations.

**Change summary:** 18 translated rows (8 renames, 2 About labels, 5 Appearance strings, 3 Pen settings strings); 1 pre-existing About description reference; 4 IDs removed.
