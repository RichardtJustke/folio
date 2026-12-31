# Folio: o que melhorar

Lista feita comparando o Folio com o **Files** (app da Microsoft Store), o **Explorador do Windows** e o **Finder** do macOS, além do uso diário relatado. A ordem é por impacto no dia a dia.

## Já feito na Alpha 0.38
- Servidores SSH salvos que aparecem como discos (sshfs + chave).
- Pendrive/HD externo já conectado aparece e monta no clique.
- Botões laterais do mouse (voltar/avançar).
- Visualização Rápida: vídeo/áudio tocam, zoom nas imagens, fallback quando a imagem não abre.
- Aplicativos padrão: troca funciona mesmo com AppImage (o Folio lê e grava o `mimeapps.list` sozinho).

## Prioridade alta (o uso diário sente falta)
1. **Prévia melhor no painel lateral (F3)**: hoje usa a miniatura de 256 px; PDFs, vídeos e documentos ficam pequenos e borrados. Gerar miniaturas "x-large" (512/1024 px, como o Finder) e tocar vídeo no próprio painel, sem ruído.
2. **Prévia de PDF de verdade** (várias páginas, rolagem) com Qt PDF, como no Quick Look do Finder e no painel de prévia do Explorer.
3. **Prévia de Office/planilhas** (docx/xlsx/odt): converter a primeira página por `libreoffice --headless` ou `onlyoffice` em segundo plano e guardar no cache.
4. **Navegar entre arquivos dentro da Visualização Rápida** com ←/→ mostrando "3 de 42", e tela cheia (F) para imagens e vídeos, como no Finder.
5. **Fila de transferências** visível (copiar/mover vários lotes, pausar, cancelar um só, ver velocidade de cada um), como no Windows 11 e no Files.
6. **Arrastar para a aba** (soltar arquivos numa aba os move/copia para a pasta dela) e **abrir pasta em nova aba ao arrastar e segurar** sobre ela (spring-loaded folders do Finder).
7. **Notificação de pendrive retirado com segurança** ("Pode remover") e ejetar o disco inteiro (`udisksctl power-off`), não só desmontar a partição.
8. **Abrir servidor direto numa pasta favorita** e "fixar pasta do servidor" nos Favoritos; reconectar sozinho ao abrir o Folio (opção por servidor).

## Prioridade média (paridade com os outros)
9. **Barra de status** opcional: "12 itens, 3 selecionados (4,2 MB) · 120 GB livres" (Explorer/Finder).
10. **Agrupar por** tipo/data/tamanho na vista em lista (Explorer e Files fazem isso; o Folio só agrupa por data).
11. **Colunas configuráveis** na lista (dimensões da imagem, duração do vídeo, autor, etiquetas) e largura salva por pasta.
12. **Visualização por pasta**: lembrar modo de vista, ordenação e tamanho de ícone de cada pasta (Finder e Explorer lembram).
13. **Galeria** para pastas de fotos/vídeos: grade grande, sem nomes, com data em cabeçalho (vista "Galeria" do Finder).
14. **Comprimir com opções** (zip/7z/tar.zst, nível, senha) e **extrair para…** com seletor de pasta.
15. **Histórico do botão voltar** com clique longo/botão direito, mostrando as últimas pastas (navegadores e Explorer).
16. **Duplicatas e arquivos grandes**: busca salva "maiores que 1 GB" e "duplicados" (hash já existe nas Propriedades).
17. **Etiquetas nas cores do Finder sincronizadas** com `user.xdg.tags` (o KDE Dolphin já lê esse atributo).
18. **Lixeira por volume** (pendrive e servidor têm `.Trash-1000` próprio) e restauração do local original.

## Prioridade baixa (polimento)
19. Ações em massa no menu de contexto de **servidores** (copiar caminho `user@host:/caminho`, abrir terminal SSH naquela pasta).
20. **Abrir terminal SSH aqui** quando a pasta está dentro de um servidor montado (`ssh -t host 'cd /pasta; exec $SHELL'`).
21. **Integração com o Git** mostrando o diff do arquivo na prévia.
22. **Sincronizar configurações** entre máquinas (exportar/importar `config.json`).
23. **Ícone novo do app** (ver artboard).

## Atalhos que vale adicionar (tudo reatribuível em Configurações → Atalhos)
- `Ctrl+Shift+T`: reabrir a última aba fechada.
- `Alt+1…9`: ir para a aba N.
- `Ctrl+Shift+E`: ejetar o volume da pasta atual.
- `Ctrl+K`: conectar a um servidor salvo (lista rápida).
- `F`: tela cheia na Visualização Rápida.
