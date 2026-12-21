# Tablet Project — Translation Addendum 3 (reviewed, v0.2.1)

**For Claude:** Apply these four localization strings to the current master. Preserve IDs and locales exactly. This file supersedes `addendum3-translated.md` for these four IDs; it does not replace the earlier localization master or addenda. Do not remove any existing IDs.

## Reviewed strings

| ID | Context | en | es | pt-BR | fr | ja | zh-CN | ko | ru | de | it |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `pset.add.search` | Add app dialog, search field hint | Search apps | Buscar aplicaciones | Pesquisar apps | Rechercher des applications | アプリを検索 | 搜索应用 | 앱 검색 | Поиск приложений | Apps suchen | Cerca app |
| `pset.add.browse` | Add app dialog, button to choose a program file | Browse… | Examinar… | Procurar… | Parcourir… | 参照… | 浏览… | 찾아보기… | Обзор… | Durchsuchen… | Sfoglia… |
| `pset.add.nomatch` | Add app dialog, search found nothing | No apps match your search. Use Browse to select a program file. | No hay aplicaciones que coincidan con la búsqueda. Usa «Examinar» para seleccionar el archivo del programa. | Nenhum app corresponde à pesquisa. Use “Procurar” para selecionar o arquivo do programa. | Aucune application ne correspond à votre recherche. Utilisez « Parcourir » pour sélectionner le fichier du programme. | 一致するアプリがありません。「参照」からプログラムファイルを選択してください。 | 没有找到匹配的应用。请点击“浏览”选择程序文件。 | 검색 결과가 없습니다. ‘찾아보기’를 눌러 프로그램 파일을 선택하세요. | По вашему запросу приложения не найдены. Нажмите «Обзор», чтобы выбрать файл программы. | Keine passenden Apps gefunden. Wähle die Programmdatei über „Durchsuchen“ aus. | Nessuna app corrisponde alla ricerca. Usa «Sfoglia» per selezionare il file del programma. |
| `pset.add.filetype` | Browse window, file type filter | Programs | Programas | Programas | Programmes | プログラム | 程序 | 프로그램 | Программы | Programme | Programmi |

## Review notes

- **All ten locales are present:** `en`, `es`, `pt-BR`, `fr`, `ja`, `zh-CN`, `ko`, `ru`, `de`, `it`.
- **Edits:** Minor improvements to the no-results guidance for concision, natural wording, consistent button references, and 'select' rather than 'choose'. The three short labels otherwise remain unchanged.
- **UI context:** `pset.add.filetype` means executable program files in the file picker. Verify the filter's actual supported extensions and operating system behavior; if it lists only `.exe` files, the user-facing filter can be more specific. Do not change extensions based on this document alone.
- **Accessibility:** The no-match text should remain separate from the Browse button's own accessible label. Don't rely on punctuation or quotes to convey the action.
- **Style:** Retain Unicode ellipsis (`…`) and native quotation marks where used. Preserve capitalization according to each locale's conventions.
- **Verification:** Editorial machine-assisted review only; a native-speaker pass is advisable before public release.

## Removed IDs

None.
