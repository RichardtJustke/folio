# Folio: o que melhorar

Lista feita comparando o Folio com o **Files** (app da Microsoft Store), o **Explorador do Windows** e o **Finder** do macOS, além do uso diário relatado. A ordem é por impacto no dia a dia.

## Já feito na Alpha 0.40
- Prévia de PDF, documentos, planilhas, código e Markdown; "3 de 42" e tela cheia na Visualização Rápida.
- Fila de transferências com pausa, barra de status, vista por pasta, vista Fotos, reabrir aba.
- Também: Prateleira, espaços de trabalho, busca por índice e refazer.

## Já feito na Alpha 0.38
- Servidores SSH salvos que aparecem como discos (sshfs + chave).
- Pendrive/HD externo já conectado aparece e monta no clique.
- Botões laterais do mouse (voltar/avançar).
- Visualização Rápida: vídeo/áudio tocam, zoom nas imagens, fallback quando a imagem não abre.
- Aplicativos padrão: troca funciona mesmo com AppImage (o Folio lê e grava o `mimeapps.list` sozinho).

## Prioridade alta (o uso diário sente falta)
1. **Prévia melhor no painel lateral (F3)**: tocar vídeo no próprio painel, sem ruído, e mostrar mais de uma página do PDF. As miniaturas já são de 512 px.
6. **Arrastar para a aba** (soltar arquivos numa aba os move/copia para a pasta dela) e **abrir pasta em nova aba ao arrastar e segurar** sobre ela (spring-loaded folders do Finder).
7. **Notificação de pendrive retirado com segurança** ("Pode remover") e ejetar o disco inteiro (`udisksctl power-off`), não só desmontar a partição.
8. **Abrir servidor direto numa pasta favorita** e "fixar pasta do servidor" nos Favoritos; reconectar sozinho ao abrir o Folio (opção por servidor).

## Prioridade média (paridade com os outros)
10. **Agrupar por** tipo/data/tamanho na vista em lista (Explorer e Files fazem isso; o Folio só agrupa por data).
11. **Colunas configuráveis** na lista (dimensões da imagem, duração do vídeo, autor, etiquetas) e largura salva por pasta.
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
- `Alt+1…9`: ir para a aba N.
- `Ctrl+Shift+E`: ejetar o volume da pasta atual.
- `Ctrl+K`: conectar a um servidor salvo (lista rápida).
