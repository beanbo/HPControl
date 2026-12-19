# HPControl

[English](../README.md) · [简体中文](README.zh-CN.md) · [हिन्दी](README.hi.md) · [Español](README.es.md) · [العربية](README.ar.md) · [Français](README.fr.md) · [বাংলা](README.bn.md) · **Português** · [Bahasa Indonesia](README.id.md) · [اردو](README.ur.md) · [Русский](README.ru.md)

Digitalize folhas frente e verso com um alimentador de uma face, gere um PDF pesquisável e confira o nível de toner antes de imprimir. O HPControl é um aplicativo independente para Windows 11 x64, compatível com determinados modelos de impressoras e scanners HP.

**[Baixar instalador](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [EXE sem instalação](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [Todas as versões](https://github.com/beanbo/HPControl/releases/latest)

![Visão geral do HPControl com dados de exemplo sobre toner, papel, contagem de páginas e fila de impressão](../docs/images/hpcontrol-overview.png)

## Primeiros passos

1. Instale o aplicativo para seu usuário ou execute o EXE avulso. Os dois arquivos são distribuídos sem assinatura digital. Antes de executar o arquivo escolhido, compare o hash SHA-256 dele com o valor em `SHA256SUMS`.
2. Adicione a impressora ao Windows e selecione-a em **Devices**. Se a impressora de rede não aparecer, tente **Connect by IP**. A impressão requer um driver compatível com o Windows.
3. Abra **Scan → Scanner** para visualizar uma página ou importar uma imagem. Salve o trabalho antes de sair. Por padrão, ao fechar a janela, o HPControl continua na bandeja do sistema. Para encerrar, escolha **Quit** no menu do ícone.

## Recursos

- **Frente e verso** — Em **Scan → Two sides**, digitalize as frentes, vire a pilha e digitalize os versos. Confira o primeiro e o último par. Se necessário, inverta a ordem dos versos ou gire-os em 180°. A opção de combinar fica disponível quando as quantidades coincidem.
- **Documentos pesquisáveis** — **Scan → OCR** usa o OCR do Windows no próprio computador para reconhecer texto em inglês e russo. Confira o nome sugerido e o texto antes de exportar um PDF pesquisável, TXT ou CSV. Revise as células das tabelas antes de usar os dados.
- **Cópias de documentos** — **Scan → ID copy** coloca os dois lados de um cartão ou duas páginas duplas de um passaporte na mesma folha A4. Ajuste o recorte e confira a prévia antes de salvar ou imprimir.
- **Economia de toner** — Cole uma captura de tela escura em **Print & queue → Economy print**. Compare a versão clareada com a original e imprima ou salve em PNG. Os percentuais indicam o nível médio de escuridão da imagem.
- **Controle da impressora** — Consulte os níveis de toner, o histórico de consumo e os alertas. Altere as preferências de impressão, pause um trabalho ou cancele-o.

## Atalho de digitalização rápida

Com o HPControl em execução, `Ctrl+Shift+S` inicia uma digitalização a partir de qualquer aplicativo. Em **Preferences → Quick scan shortcut**, digite a combinação ou selecione **Record** e pressione as teclas. Clique em **Apply** para salvar. **Esc** cancela a captura. Desative o atalho para manter a combinação salva. **Clear** remove a combinação e **Reset** restaura o padrão. Se o Windows rejeitar o novo atalho, o anterior continuará ativo.

![Controles para gravar, aplicar, remover e restaurar o atalho](../docs/images/hpcontrol-shortcut.png)

## Compatibilidade e dados

A interface está disponível em inglês e russo. O OCR exige os componentes dos respectivos idiomas no Windows. A detecção e a consulta de status foram verificadas em uma HP Color Laser MFP 179fnw. Os testes usaram digitalizações simuladas e uma impressora virtual. O suporte a eSCL, WIA, informações de suprimentos e manutenção depende do modelo e do driver.

As configurações e o histórico de toner ficam em `%LOCALAPPDATA%\HPControl`. A pasta padrão das digitalizações é `Pictures\HPControl Scans`. Use uma rede local confiável. Alguns protocolos de impressora usam HTTP sem criptografia. A manutenção com senha exige um certificado HTTPS confiável. O HPControl não tem vínculo com a HP.

[Compilação e testes](../BUILDING.md) · [Relatar um problema](https://github.com/beanbo/HPControl/issues) · [Avisos de terceiros](../THIRD-PARTY-NOTICES.txt)
