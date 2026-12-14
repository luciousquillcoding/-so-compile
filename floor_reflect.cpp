// FloorReflect v2.12.0 - chão reflexivo (screen-space) para Minecraft Bedrock 1.26.x (Android, GLES3)
// Formato: preload-native (.levipack), mesmo esquema do DynamicShadows.
//
// Como funciona (resumo):
//  1. Hooks (pl::memory::hook) em funções GL e eglSwapBuffers, achadas via eglGetProcAddress.
//  2. Rastreia os FBOs do jogo (cor/profundidade em textura) e conta draw calls por FBO.
//  3. v1.3: o gatilho principal agora é o CLEAR DE PROFUNDIDADE (glClear/glClearBufferfi/fv).
//     O jogo limpa a profundidade antes de desenhar a mão/UI; na v1.2 o reflexo rodava DEPOIS disso,
//     quando só a mão ainda tinha profundidade (por isso só a mão ficava rosa e o mundo não).
//     Agora roda um passe fullscreen (normal reconstruída da profundidade + ray-march) no ponto em
//     que o buffer de profundidade ainda tem o mundo. Funciona com FBO 0, FBO com textura OU
//     renderbuffer de cor/profundidade.
//  4. Tudo é logado no logcat (tag FloorReflect) para ajustar o que o jogo fizer diferente.
//
// v2.14.0: SO REFLEXO DA AGUA. Removidos o reflexo do CHAO e o das LATERAIS DOS BLOCOS (paredes, da 2.13.0): no passe de reflexo, qualquer pixel que nao seja agua e' descartado
//   (FR_WATER_ONLY). Continuam: reflexo da agua (ceu/nuvens/sol/Fresnel), e os efeitos de ceu que nao sao reflexo (nuvens, sol, estrelas, End/buraco negro, god rays, respingos de chuva).
//   O pre-passe de folhas (so servia o reflexo do chao) fica desligado. Sliders so do chao (strength, steps, leaf_fill...) continuam aceitos no config mas nao tem mais efeito na agua.
// v2.12.6: BOTOES DE DESFAZER E RESETAR no jogo (pl::modmenu::ButtonBuilder, botoes flutuantes ligados ao modulo). "Undo" volta todos os ajustes ao estado de quando o jogo abriu; "Reset" volta ao padrao de fabrica.
//   Os sliders do menu podem continuar mostrando o valor antigo ate reabrir o menu (a API nao tem como o mod empurrar valores de volta); o efeito no jogo e no settings.txt vale na hora.
// v2.12.5: (1) log tambem em arquivo: <pasta do mod>/config/floorreflect.log (truncado a cada launch, ~256 KB, flush por linha; cada hook e logado ANTES de instalar, entao o
//   ultimo "hook:"/"alt: hookando" do arquivo aponta o culpado de um crash). (2) glDiscardFramebufferEXT deixou de ser hook inline (stub de extensao da libEGL); agora so entra pela
//   interceptacao do eglGetProcAddress (kAlt/ImplDiscard). (3) shaders de reflexo sanitizam a saida (NaN/Inf -> cor da cena; clamp 0..64) contra quadrados pretos em Mali.
// v2.12.4: CORRECAO DO MUNDO ESCURO (ceu normal, terreno/entidades pretos). saveState/restoreState cobriam so as unidades de textura 0-9, mas a nebulosa do End (unidade 11) e os god rays (unidade 12)
//   deixavam textura e sampler presos nessas unidades: o jogo (que usa unidades altas p/ lightmap/atlas) passava a amostrar a nossa textura. Agora salva/restaura 16 unidades + a caixa do glScissor (spaceBakeStep a alterava).
// v2.12.3: hooks substitutos agora por INTERCEPTACAO do eglGetProcAddress (nao perguntam mais por ~85 nomes no carregamento: a libEGL do Android tem tabela fixa de forwarders de extensao e eles sao stubs pequenos demais p/ hook inline).
//   Menu: "mali_fix" (v2.12.2) e "alt_hooks" ligam/desligam em tempo real, para isolar qual causa um defeito sem logcat.
// v2.12.2: CORRECAO MALI (Arm errata SDEN-3735689, erratum 4312758, cat. A, sem correcao no driver, OpenGL ES, drivers r35p0+; vale p/ Mali-G615/G715/G710 etc.): glInvalidateFramebuffer num passe SEM draws,
//   com a textura compartilhada entre FBOs, faz a leitura posterior pegar a superficie errada (imagem corrompida). O hook agora NAO repassa invalidate/discard ao driver em passes sem draws, so em GPU Mali/Immortalis.
//   O mod nunca amostra a textura que esta anexada ao FBO onde desenha (a cena e copiada antes), entao o outro problema documentado da Mali (feedback loop textura/FBO) nao se aplica. Chave: FR_MALI_FIX.
// v2.12.1: HOOKS SUBSTITUTOS (compatibilidade). Aparelhos/drivers que nao usam as funcoes GL/EGL hookadas (ES2 com OES/EXT, MSAA render-to-texture, instanced via ANGLE/EXT/NV, base-vertex/base-instance,
//   glProgramUniformMatrix4fv, eglSwapBuffersWithDamageKHR/EXT) agora tem hooks equivalentes que rodam a MESMA logica dos normais (rastrear FBOs, contar draws, clear/invalidate de profundidade, estado do
//   depth test, matrizes de camera e fim de quadro). Cada alvo tem detour/original proprios; enderecos repetidos sao pulados; uma guarda por familia (por thread) evita contar duas vezes quando um substituto
//   cai dentro do hook normal. Chaves no codigo: FR_ALT_HOOKS (liga/desliga) e FR_ALT_DLSYM_ALSO (hookar tambem o endereco exportado pelas libs). O logcat mostra "alt: ..." por funcao.
// v2.12.0: GOD RAYS (raios de sol / crepusculares). Dois passes novos, so com o sol em frente a camera (vSunD/vSunK do VS: segue o sol do jogo, some de noite e no End/Nether):
//   (1) GERACAO num alvo pequeno (menu god_res, 25% da tela por eixo = 1/16 dos pixels, RGBA8 limpo a cada quadro): cada pixel anda god_samples passos em direcao a posicao do sol na tela
//       (ate 0,5 tela fora dela) e soma onde a profundidade e ceu (luz passa) - nuvens da cupula (cloudAt) tapam, arvores/morros/terreno tapam; peso cai a cada passo (decay), passo com
//       jitter por pixel (sem faixas); cor quente que laranja com o sol baixo. (2) COMPOSICAO aditiva em resolucao cheia (1 leitura bilinear + dither, sai por discard onde nao ha raio).
//   Roda so com sol ligado (sun > 0), Overworld (g_dimVis), ceu na tela (g_skyFrac > 0) e sem estar submerso. Menu: godrays (forca %, 0 desliga), godrays_samples, godrays_res.
//   O LITE nao tem god rays (nem sol).
// v2.11.2: DESEMPENHO (End e chuva). (1) A nebulosa do skybox (fbm 3D, ~56 hashes por pixel) agora e ASSADA UMA VEZ numa textura equirretangular 1024x512 (4 faixas de 128 linhas em 4 quadros,
//   sem pico) e o passe so faz 1 leitura; estrelas e cadentes continuam procedurais (baratas). A deriva lenta da nebulosa foi removida (ela era o motivo de nao poder assar).
//   (2) Os passes de resolucao cheia (skybox e respingos) so rodam quando ha o que pintar: skybox so com ceu visivel; respingos so com chao visivel (olhando reto pra cima = pula).
//   (3) Respingos: rejeita pelo horizonte ANTES de ler a profundidade (metade de cima da tela sai sem leitura), reconstroi a posicao a partir da mesma leitura (sem 5 leituras extras de
//   viewPos fora do caso raro), alcance 28 blocos (era 32) e so 1 camada de aneis alem de 14 blocos. (4) Cadentes: o laco para na quantidade ativa (uEnd.z).
// v2.11.1: DETECCAO DE CHUVA PELOS TRACOS NA TELA. A heuristica do ceu cinza da 2.11.0 nao pegava (o ceu fica azul mesmo na chuva). Agora um passe de evidencia 24x12 (a cada 6 quadros,
//   mesma cadencia da evidencia de dimensao, lendo a COPIA da cena antes dos passes do mod) sorteia ~14 mil pixels de CEU por rodada e procura TRACOS FINOS: pixel que difere dos dois lados
//   (+-3 px, perpendicular ao traco) e continua pelo menos +-3 px ao longo do traco. A direcao do traco e a vertical do mundo projetada na tela (radial a partir do ponto de fuga),
//   nao precisa ser vertical na tela. Placar com memoria (x0.9 por rodada + acertos) e histerese ligam/desligam a chuva (fade 1 s subindo / 3 s descendo). So conta com ceu visivel
//   (>= 800 amostras); olhando pro chao mantem o ultimo estado. Menu: rain_sens (1..100, 50 padrao; maior = liga com menos tracos). O logcat mostra "chuva: ..." a cada ~40 rodadas.
// v2.11.0: RESPINGOS DE CHUVA NO CHAO (porte do nlRainSplash). Passe proprio em resolucao cheia (ovl 3, aditivo): so em pixels de terreno ate 32 blocos, sem agua, so face voltada pra cima
//   (normal da profundidade) e sem teto por cima (3 amostras de profundidade pra cima; sem lightmap o mod nao sabe o que e ceu aberto). Chuva: o mod nao enxerga o clima, entao
//   rain_splash 1 = AUTO (tracos de chuva no ceu, v2.11.1; so Overworld) | 2 = SEMPRE (teste/noite) | 0 = desliga. Menu: rain_splash e rain_splash_str (%).
//   LIMITE: o mod nao conhece a posicao absoluta da camera, so a rotacao: o padrao dos aneis e ancorado na CAMERA (x,z relativos). Parado fica perfeito; andando os aneis deslizam junto.
// v2.10.0: END SEM NEBLINA + CEU ESPACIAL + ESTRELAS CADENTES. A neblina roxa da v2.9.2 foi REMOVIDA (passe, shader, menu end_fog/end_fog_dens; as chaves antigas sao ignoradas).
//   No lugar, o MESMO passe de resolucao cheia (blend dst*T + R, so em pixels de ceu/vazio, so no End detectado, fade 2 s) desenha:
//   (1) SKYBOX DE ESPACO: nebulosa roxa/magenta/azul/avermelhada (fbm 3D na direcao do mundo, deriva bem lenta) + 2 camadas de estrelas (finas e brilhantes, com cintilar). Menu: end_sky (%, 0 = ceu original).
//   (2) ESTRELAS CADENTES: riscos com cabeca branca/rosa e cauda afunilada roxa -> azul, que cruzam o ceu em arco (circulo maximo) e somem; cada uma nasce de novo em outro ponto,
//       de preferencia na frente da camera (so o nascimento usa a camera; em voo ficam presas ao mundo, como o buraco negro). Menu: end_shooting (quantidade 0..10) e end_shooting_bright (%).
//   Custo: a CPU calcula 10 vec4 x4 por quadro; no shader, estrela fora do alcance = 1 produto escalar + 1 comparacao. O buraco negro continua POR CIMA.
// v2.9.2: NEBLINA ROXA NO END (removida na v2.10.0) + REFLEXO DO BURACO NEGRO + tamanho do buraco negro no preset Desempenho (menu: bh_size_perf, padrao 45).
//   Neblina: passe proprio em resolucao cheia (blend dst*T + R) com a mesma deteccao de End do buraco negro: no terreno cresce com a distancia (1 - exp(-d*dens)); no ceu/vazio sobe do horizonte;
//   manchas lentas presas ao mundo. Menu: end_fog (forca %, 0 desliga) e end_fog_dens. O buraco negro agora SEMPRE sai no passe proprio (fica por cima da neblina).
//   Reflexo do buraco negro (chao/agua): espelho do plano, versao barata do shader (sem fbm), so onde o raio escapa pro ceu. Menu: bh_refl (%, 0 desliga).
// v2.9.1: BURACO NEGRO EM RESOLUCAO CHEIA + ROXO. Com o reflexo em resolucao reduzida (50%/25% no preset Desempenho) o buraco negro saia borrado e com a borda da sombra serrilhada.
//   Agora, com o alvo reduzido, ele ganha um passe PROPRIO em resolucao cheia (blend: dst*T + R; so no ceu; fora do disco nem le a profundidade), independente do preset. Disco/anel/raios em tons de roxo.
//   Shader: fbm do disco/raios so onde a mascara > 0 (mesmo resultado, bem mais barato), dither leve no brilho (sem faixas de cor). Tamanho padrao 120 (maximo).
// v2.9.0: BURACO NEGRO NO END. Porte do shader de tela cheia (Gargantua: sombra, anel de fotons, disco, raios) para um sprite no ceu, numa direcao FIXA do mundo (menu: bh_*).
//   So aparece no End: a maquina de estados da dimensao agora distingue End (vazio abaixo do horizonte) de Nether (fog vermelho) e faz fade proprio (uDim.z). bh_mode 1/2 forcam (teste).
//   O sol e as nuvens continuam desligados no End pela logica da v2.8.0. Fora do disco o custo e 1 produto escalar + 1 comparacao.
// v2.8.13: reflexo do sol na agua SEM ondulacoes: a normal da onda animada (wWave) saiu de sunWaterGlow; o brilho de Mie agora e' liso (normal plana).
// v2.8.12: reflexo do sol na agua trocado pelo modelo do skywaterreflection2 (normal de onda animada + espalhamento de Mie: brilho largo, borrado e quente); sem nuvens.
// v2.8.11: o brilho na agua aberta so aparece POR CIMA d'agua (exige cor do mar diferente do ceu no horizonte); debaixo d'agua nao aparece mais.
// v2.8.10: o brilho tambem aparece na agua ABERTA longe (pixels cuja profundidade cai como ceu), e estica rumo ao horizonte no por do sol (antes so aparecia na parte rasa perto, parecendo estar no fundo).
// v2.8.9: AGUA: o brilho de faiscas (v2.8.8) saiu; volta um reflexo REDONDO e MACIO, ~25% menor que o disco antigo, borrado, com nucleo brilhante; sol baixo estica na vertical (coluna do por do sol).
// v2.8.8: REFLEXO DO SOL REFEITO. (1) AGUA: o espelho exato do sprite (um disco branco GIGANTE no reflexo) virou BRILHO DE SOL na agua (glitter): lobo especular
//   (Beckmann, via meio-vetor com ondulacao imaginaria) em volta da direcao do sol + faiscas animadas. De cima e' uma mancha de faiscas pequena; no por do sol (sol baixo)
//   o lobo estica sozinho numa COLUNA vertical de brilho na direcao do sol (como nas referencias). Longe/rasante as faiscas se fundem num brilho liso (sem cintilar).
//   Cor do brilho esquenta (laranja) com o sol baixo. A largura do brilho acompanha 'Sol: tamanho'; 'Sol: reflexo na agua' controla a intensidade.
//   (2) CHAO: o brilho agora usa a direcao do espelho do PLANO (nao a normal ruidosa de cada pixel) -> mancha REDONDA e continua (antes quebrava em pedacos), com
//   nucleo suave (sem aro amarelo) e ~5x mais forte (antes ~4% de opacidade; agora ~20-30% no centro com o padrao). Nao depende mais do ray-march falhar. 'Sol: brilho no chao' ajusta.
// v2.8.7: POR DO SOL: a cor do ceu muda com o azimute e enganava (1) o detector de camera submersa (subD, agora so evidencia de seco) e (2) a deteccao do Nether por fog vermelho (mais exigente e mais lenta).
// v2.8.6: olhando pro sol, o halo do vanilla (ceu mais claro que a LUT) era lido como 'ceu de debaixo d'agua' e desligava o passe inteiro; agora so ceu mais ESCURO conta.
// v2.8.5: NUVENS+SOL SUMIAM AO MEXER A CAMERA (aparecia o sol branco do jogo): o detector de camera submersa media 'acima do horizonte' com o
//   pra-cima do quadro ANTERIOR (outro referencial de camera). Com giro rapido/FPS baixo a agua abaixo do horizonte contava como acima, o estado ligava e o passe inteiro era descartado.
//   Agora usa o pra-cima do quadro atual; liga em 3 quadros e solta mais rapido.
// v2.8.4: NUVENS SUMIAM AO OLHAR PRA CIMA/BAIXO VARIAS VEZES: a confianca da matriz de camera caia rapido (parede de frente virava "chao" falso) e fechava o portao das nuvens. Decaimento 8x mais lento e so com discordancia forte.
// v2.8.1: (1) AGUA SUMIA OLHANDO RETO PRA BAIXO: o detector de camera submersa (sinal C: sem ceu + tela toda azulada) disparava ao olhar a agua de cima e descartava o passe INTEIRO
//   (por isso o FPS subia). Agora, sem ceu e sem nada perto do horizonte, o estado submerso fica congelado no valor anterior. (2) QUADRADOS NO REFLEXO: o cache de nuvens
//   refazia cada ladrilho num instante diferente e o vento/oitavas dependem do tempo, entao as nuvens nao batiam nas emendas. Agora o cache tem 2 buffers e cada
//   geracao usa UM tempo para todos os ladrilhos; so troca quando a geracao inteira esta pronta.
// v2.8.3: REFLEXO DA AGUA SO ONDE FAZ SENTIDO. (1) mascara de agua por vizinhanca (rasos claros/agua esverdeada nao falham mais, sumindo o corte em retalhos);
//   (2) reflexo de geometria so quando o objeto esta mais longe que o ponto d'agua (copa/tronco proximos nao aparecem mais refletidos em agua distante).
// v2.8.2: MOVIMENTO SUAVE DAS NUVENS. O cache guarda a geracao atual e a ANTERIOR (3 buffers) e o shader mistura as duas com uma rampa 0->1 entre trocas
//   (em vez de pular a cada troca). Sem emendas: os ladrilhos de cada geracao continuam com o mesmo tempo. Custo: +1 leitura de textura por pixel de nuvem, +4 MB.
// v2.8.0: SOL E NUVENS POR DIMENSAO (End/Nether sem sol nem nuvens, Overworld intacto). O mod so enxerga o jogo via GL, entao a dimensao e' INFERIDA:
//   (1) TELA DE CARREGAMENTO: se ficar > dim_gap s (padrao 2 s) sem desenhar a cena 3D e ela voltar, conta como troca de mundo/dimensao: zera o que foi aprendido
//   (LUT do ceu, probe; o azul do Overworld ficava preso e o sol/nuvens apareciam no End), e comeca assumindo Overworld com FADE-IN (3.5 s; 1 s se a dimensao anterior era Nether/End).
//   Memoria: se a dimensao anterior era Overworld ha < 5 min, retoma (fade lento); sem memoria ou expirada, assume Overworld.
//   (2) EVIDENCIA (passe 2x1 a cada 6 quadros, leitura assincrona por PBO): ceu claro => Overworld CONFIRMADO (so um novo carregamento tira); ceu/vazio ABAIXO do horizonte
//   (End), fog vermelho (Nether) ou ceu escuro com o sol previsto no alto (relogio do rastreador) => Nether/End: sol e nuvens fazem fade-out. Escuro sozinho NAO desliga (noite do Overworld).
//   (3) Menu: dim_mode 0 Auto | 1 Sempre ligado | 2 Sempre desligado; dim_gap = tempo minimo (x0.1 s) de tela de carregamento. Tudo logado no logcat (prefixo "dim:").
//   Tambem: o fade do sol de noite media so o bin do zenite da LUT (ignorando a confianca = dado velho); agora e' a media dos bins aprendidos. No reflexo, as nuvens
//   nao forcam mais confianca 1 no ceu aprendido quando estao desligadas pela dimensao.
// v2.7.1: CORRECAO DE REFLEXO/NUVENS QUE SOMEM OU BUGAM. Removidos: (1) tolerancia de folhas (acertos falsos do raio em bordas -> cor errada no lugar do ceu/nuvens);
//   (2) teste de planaridade (apagava o reflexo no chao distante/rasante conforme o angulo); (3) estilo de nuvens em BLOCOS (so POM volumetrico agora, com a
//   compensacao de vento por faixa); (4) sinal B ("forte") da camera submersa, que desligava tudo com neblina/montanha/noite; os demais sinais agora sao vetados
//   quando o ceu normal esta visivel. Corrigido: as nuvens nao somem mais so porque o AMBIENTE medio da elevacao tem copa/morro (so a memoria direcional apaga).
// v2.7.0: REFLEXO EM MEIA RESOLUCAO + OTIMIZACOES. (1) O passe principal (ray-march, ceu, nuvens, sol, agua) agora desenha num alvo menor (menu: res_scale, padrao 50%)
//   e um passe de COMPOSICAO em resolucao cheia faz o upsample com peso por PROFUNDIDADE (bilateral: o reflexo nao vaza nas silhuetas) e aplica por cima da cena:
//   a imagem do jogo continua nitida, so o reflexo e' de baixa resolucao. 100 = caminho antigo (resolucao cheia). (2) O alvo e' LIMPO (glClearBufferfv) em vez de carregado
//   (GPUs tile-based nao precisam ler o conteudo antigo) e a composicao descarta cedo (4 leituras) onde nao ha reflexo. (3) Aprendizado do ceu / probe / sol agora ALTERNA
//   entre quadros (antes os 3 passes caiam no mesmo quadro = pico de frame time; a taxa de cada um e' a mesma). (4) Novo: DISTANCIA MAXIMA do reflexo (max_dist, 0 = sem limite):
//   pixels alem dela nem entram no ray-march e o reflexo some suavemente nos ultimos 30%. (5) saveState/restoreState cobrem 10 unidades de textura (a unidade 8, usada
//   pelo uSkyFill da v2.6.1, vazava o bind pro jogo).
// v2.6.1: (1) NUVENS MAIS NITIDAS: cache 512 -> 1024, em 8x8 ladrilhos com culling nos 2 eixos (so o que a camera ve, direto ou refletido, e' refeito; mesmo numero de
//   pixels por quadro que a v2.5.x gastava a 512). (2) CHAO/AGUA: a busca do bin de ceu aprendido mais proximo (ate 126 leituras POR PIXEL quando o zenite nunca foi visto,
//   na tela inteira olhando pra baixo) virou um passe de 64 pixels (LUT preenchida, uSkyFill, unidade 8). Mesmo resultado.
// v2.6.0: NUVENS MAIS LEVES (mesma qualidade). (1) CULLING do cache: so as faixas (1/16) que a camera ve, direto ou refletido em agua/chao, sao redesenhadas;
//   (2) AGENDAMENTO: nuvens em blocos refeitas a cada 2 s por faixa (o vento e' compensado na leitura, sem degraus), POM a cada 0,14 s; quadros sem faixa vencida
//   nao trocam de FBO (antes todo quadro); (3) blocos: removidas 2 das 4 camadas do shader que nunca contribuiam (saida identica). FR_CLOUD_CULL = 0 desliga o culling.
// v2.5.2: CAMERA SUBMERSA - novo sinal (ceu visivel tingido, diferente do ceu aprendido a seco), saida do estado mais lenta sem evidencia de seco e aprendizado parado assim que o estado sobe (>0.15).
// v2.5.1: NUVENS MAIS NITIDAS - cache da cupula 256x256 -> 512x512 (atualizado em 8 faixas por quadro).
// v2.5.0: OTIMIZACAO (sem mudar o visual). (1) NUVENS em CACHE: as nuvens (blocos ou POM) deixaram de ser recalculadas em todo pixel de ceu e em todo pixel de
//   chao refletindo ceu; agora um passe pequeno (256x256, atualizado em faixas, 1/4 por quadro) desenha a cupula do ceu numa textura (projecao estereografica,
//   RGBA8 pre-multiplicado) e o passe principal so faz 1 leitura. (2) SOL: direcao, fade dia/noite, "sol visivel" e o portao da matriz eram recalculados por pixel
//   (trigonometria + leituras de textura); agora saem do vertex shader (constantes do quadro, flat) e o sprite so e' avaliado perto do disco (teste exato do cosseno).
//   (3) agua nao calcula mais a normal por profundidade (usa o "pra cima"). (4) asin/atan por aproximacao polinomial; busca do probe 12 -> 6 leituras; 1 divisao
//   por passo do raio. (5) aprendizado do ceu/probe a cada 2 quadros (peso x2) e rastreador do sol a cada 4 (eram passes de render separados todo quadro).
// v2.4.0: SOL SEGUE O JOGO - um passe 1x1 acha o sol do vanilla (quadrado branco puro no ceu), converte pra direcao no mundo e guarda o
//   angulo no plano do caminho (nascente em +X, zenite em +Y, giro em torno de Z, 24000 ticks = 1200 s). Sem o sol visivel, continua pelo relogio.
// v2.3.0: (1) SOL PROPRIO (sprite da imagem do sol, direcao fixa no mundo via menu) desenhado no ceu e REFLETIDO na agua (espelho) e no chao (brilho largo);
//   (2) AGUA: reflexo nao pinta mais nuvens/ceu por cima de terreno visivel (a direcao refletida que cai em geometria na tela reflete a geometria) e
//   (3) CAMERA SUBMERSA: detector (agua acima do horizonte / mundo todo azulado) desliga TODO o passe (reflexo, nuvens, sol) e o aprendizado do ceu/probe
//   enquanto voce esta debaixo d'agua (menu: water_sub 0 desliga | 1 normal | 2 forte).
// v2.2.1: gatilho do clear de profundidade tem preferencia sobre depthOff/invalidate/bind0 (esses disparavam antes da agua ser desenhada). v2.2.0: agua TRANSPARENTE (desfaz o azul estimado) + Fresnel proprio da agua (padrao 0 = forte, mostra nuvens). v2.1.1: AGUA achada pela COR (a agua nao entra na profundidade): reflexo de ceu+nuvens por Fresnel, sem ondas, com clareza ajustavel; chao comum volta ao reflexo normal. v2.1.0: porte do skywaterreflection2 - nuvens em BLOCOS (menu: cloud_style) e AGUA sem ondas/transparente com Fresnel Skywater (menu: water). v2.0.2: olhando RETO - estimador do "pra cima" com prior (parede de frente nao sequestra mais), confianca da matriz desce devagar, chao distante com normal de base maior e limiar relaxado, log do estado. v2.0.1: ANTI-PISCADA - (1) limiar de draws com histerese (frames com poucos draws nao pulam mais o reflexo); (2) projecao/view escolhidas por CONTINUIDADE e na hora do reflexo (sem 1 frame de atraso, sem alternar com matrizes da mao/sombra); (3) confianca da matriz no estado do "pra cima": o portao das nuvens/probe nao cai mais ao girar a camera; (4) contador sem_reflexo no logcat.
// v2.0.0: nuvens trocadas de N camadas de fbm (volume falso) por POM (Parallax Occlusion Mapping): 1 heightfield + ray-march com paralaxe, barriga sombreada e auto-sombra; "camadas" virou "passos POM"; presets recalibrados p/ a mesma cobertura. v1.9.1: o "pra cima" passa a seguir a matriz quando nao ha chao na tela (olhando pra cima as nuvens sumiam). v1.9.0: nuvens tambem pintadas no CEU VISIVEL + presets de nuvens (Leve/Balanceado/Qualidade/Ultra) + menu manual. v1.8.4: nuvens aplicadas por ultimo (a borda apagava), independentes do probe, cobertura maior por padrao. v1.8.3: nuvens tambem sobre o ceu visivel refletido + fallback sem matriz. v1.8.2: NUVENS procedurais estilo Bicubic (porte do bsbeClouds + textura voronoi embutida) no reflexo do ceu, presas ao mundo via a matriz do probe; 5 ajustes no menu. v1.8.1: probe agora e' atualizado por GATHER (passe de tela cheia 512x128, bilinear: sem blocos); direcoes nunca vistas herdam o que foi visto em elevacoes MENORES na mesma direcao (a copa "sobe"); a BORDA da 1.7.0 desliga quando o probe esta ativo (era ela que esticava listras verticais); novo ajuste de Fresnel. v1.8.0: PROBE POR DIRECAO - memoria do ambiente indexada por azimute x elevacao do MUNDO (usa a rotacao da camera capturada das matrizes do jogo), aprendida dos pixels acima do horizonte; quando o raio sai da tela (olhando pro chao) a copa/morros vistos antes voltam. Autovalida contra o "pra cima" estimado; se a matriz nao for achada, cai no comportamento da 1.7.0. v1.7.0: BORDA - quando o raio sai pelo topo do quadro e a linha de cima da tela esta acima do horizonte (ceu/copa), reflete a cor dessa linha (menu: "Borda"). v1.6.3: memoria de ambiente por elevacao (copa fora da tela). v1.6.2: tolerancia de folhas tambem de perto. v1.6.1: folhas sem pre-passe (tolerancia no raio, ajustavel no menu). v1.6.0: MENU no jogo (pl::modmenu, o mesmo menu do LeviLauncher que o DynamicShadows/framegen usam):
//   presets Desempenho / Balanceado / Qualidade + ajustes manuais; valores salvos em <pasta do mod>/config/settings.txt.
//   Compila contra os headers reais do preloader-android (build.sh usa $HOME/preloader-android/include).
//
// ATENÇÃO: nunca foi testado em aparelho. As constantes abaixo são o primeiro lugar pra mexer.

#include <GLES3/gl32.h>
#include <EGL/egl.h>
#include <android/log.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <array>
#include <mutex>
#include <initializer_list>
#include <type_traits>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <string>
#include <string_view>
#include <dlfcn.h>
#include <sys/stat.h>
#include <pl/ModMenu.hpp>      // SDK preloader-android (include/pl/ModMenu.hpp)

// ---------------- configuração (as não-const são ajustadas pelo menu; veja applySettings) ----------------
static const int   FR_MIN_DRAWS   = 25;     // draws mínimos no frame p/ considerar que a cena 3D foi desenhada
static const int   FR_SWAP_FALLBACK = 1;    // 1 = se nenhum gatilho disparar, reflete no eglSwapBuffers
static const int   FR_DEBUG_MODE  = 0;      // 0=normal 1=mostra profundidade (cinza; ceu=azul) 2=mostra mascara de chao (verde)
static const float FR_DEBUG_TINT  = 0.0f;   // 0 = sem tint rosa (so as cores reais do reflexo). >0 pinta o que for detectado como chao (teste)
static int         FR_STEPS       = 24;       // passos do ray-march (menos = mais leve p/ Mali)
static float       FR_STEP_LEN    = 0.18f;  // tamanho do 1º passo (blocos); cresce a cada passo
static float       FR_THICKNESS   = 0.9f;   // espessura assumida das superfícies na profundidade
static float       FR_F0          = 0.20f;  // refletividade base (0.04 = grama/dielétrico real; maior = mais espelhado)
static float       FR_SKY_STRENGTH = 1.0f;  // força do reflexo do céu/sol quando o raio escapa da tela
static const int   FR_UI_TRIGGER  = 1;      // 1 = reflete ANTES da UI (1o glDisable(DEPTH_TEST)); evita tingir/refletir hotbar e botoes
static const bool  FR_WATER_ONLY = true;   // v2.14.0: true = so a agua reflete (chao e paredes desligados). Mude p/ false so junto com o shader do chao (parte morta, nao testada)
static int         FR_LEAF_FILL   = 1;      // v1.5.0: 1 = tapa os buracos das folhas SO no reflexo (pre-passe em meia resolucao); 0 = desliga
static const float FR_LEAF_FRAC   = 0.30f;  // maior buraco a tapar, em fracao do bloco (0.30 ~ 5 texels). Maior = tapa buracos maiores, mas engorda silhuetas
static const float FR_LEAF_MARGIN = 0.5f;   // (blocos) o vizinho precisa estar pelo menos isso mais perto que o buraco
static const int   FR_LEAF_MIN    = 4;      // de 5 vizinhos (lados/cima) quantos precisam ser "folha" p/ o pixel contar como buraco (4 = nao engorda borda de copa)
static const float FR_LEAF_TOL   = 0.0f;   // v2.7.1: REMOVIDA (sempre 0; o shader nao usa mais). Era:   // v1.6.1: tolerancia (blocos) p/ folhas SEM pre-passe; 0 = desliga. Ver "leafHit" no shader
static const float FR_LEAF_HOLE  = 0.5f;   // v1.6.2: o raio so ganha a tolerancia se a amostra anterior viu superficie >= isso (blocos) atras dele. De perto o furo mostra folha/tronco INTERNO (~1 bloco atras), nao ceu, entao o limite antigo (2.0) nunca disparava
static float       FR_FRES_POW   = 5.0f;   // v1.8.1: expoente do Fresnel (Schlick). 5 = fisico; menor = reflexo mais forte de perto (chao perto de voce, olhando pra baixo)
static int         FR_CLOUD_LAYERS = 4;     // v1.8.2: nuvens procedurais (estilo Bicubic) no reflexo do ceu. camadas = custo/volume (0 = desliga; movel ~5)
static float       FR_CLOUD_DENS   = 1.2f;  // maior = MENOS nuvens (0.9 muitas ~ 2.4 poucas). Vem do menu (cobertura %)
static float       FR_CLOUD_SCALE  = 0.7f;  // maior = nuvens menores
static float       FR_CLOUD_SPEED  = 1.0f;  // velocidade do vento
static float       FR_CLOUD_BRIGHT = 1.5f;  // brilho do lado iluminado
// v2.7.1: o estilo de nuvens em BLOCOS foi removido; so existe o POM volumetrico.
static float       FR_WATER_CLEAR  = 1.0f;  // v2.2.0: transparencia da agua (0..1)
static float       FR_WATER_TINT   = 0.5f;  // v2.2.0: opacidade estimada do azul da agua (0..0.9)
static float       FR_WATER_FRES   = 0.0f;  // v2.2.0: Fresnel da agua: 0 = forte (mostra nuvens), 1 = so rasante
static float       FR_WATER        = 1.0f;  // v2.1.0: 0..1 = estilo agua do skywaterreflection2: sem ondas (normal plana), reflexo so por Fresnel (a textura original fica visivel)
static float       FR_SUN_BRIGHT   = 1.0f;  // v2.3.0: brilho do sol proprio (0 = desliga)
static float       FR_SUN_SIZE     = 0.15f; // raio do sprite do sol (tangente do angulo; 0.20 ~ 11 graus)
static float       FR_SUN_AZ       = 0.611f;// azimute do sol no mundo (rad)
static float       FR_SUN_EL       = 0.733f;// elevacao do sol (rad)
static float       FR_SUN_WATER    = 1.0f;  // forca do reflexo do sol na agua
static float       FR_SUN_GROUND   = 0.6f;  // forca do brilho do sol no chao
static int         FR_SUN_NIGHT    = 1;     // 1 = o sol some quando o ceu aprendido escurece (noite)
static int         FR_SUB_MODE     = 1;
static int         FR_SUN_FOLLOW   = 1;     // v2.4.0: 1 = o sol segue a hora do jogo (precisa ver o sol do vanilla ao menos uma vez); 0 = direcao fixa do menu
static float       FR_SUN_AXIS     = 0.0f;  // giro (rad, em torno de Y) do plano do caminho do sol, se o nascente nao for +X no seu mundo     // v2.3.0: deteccao de camera submersa: 0 desliga | 1 normal | 2 forte
static float       FR_CLOUD_SKY    = 1.0f;  // v1.9.0: opacidade das nuvens pintadas no CEU VISIVEL (0 = so no reflexo)
static int         FR_CLOUD_OCT    = 4;     // v1.9.0: oitavas maximas do fbm (1..4): menos = mais leve
static float       FR_PROBE_MIX  = 0.8f;   // v1.8.0: peso do probe por direcao (ambiente lembrado) quando o raio sai da tela. 0 = desliga
static float       FR_EDGE_MIX   = 0.0f;   // v1.7.0: reflexo da linha de cima da tela quando o raio sai pelo topo (copa/ceu acima do quadro). 0 = desliga
static float       FR_ENV_MIX    = 0.7f;   // v1.6.3: quanto do "ambiente aprendido" (copa/cenario acima, visto antes) entra no reflexo quando o raio sai da tela. 0 = desliga
static const int   FR_PLANAR_PX  = 0;      // v2.7.1: teste de planaridade REMOVIDO (sempre 0; o shader nao usa mais)
static int         FR_DIM_MODE   = 0;      // v2.8.0: 0 = auto por dimensao | 1 = sol/nuvens sempre ligados | 2 = sempre desligados
static float       FR_DIM_GAP    = 2.0f;   // v2.8.0: segundos minimos sem cena 3D para contar como tela de carregamento
static float       FR_BH_BRIGHT  = 1.0f;   // v2.9.0: brilho do buraco negro (0 = desliga)
static float       FR_BH_SIZE    = 1.20f;  // v2.9.0: raio (tangente do angulo) do efeito inteiro; a sombra preta e ~30% disso
static float       FR_BH_AZ      = 3.49f;  // v2.9.0: azimute no mundo (rad)
static float       FR_BH_EL      = 0.61f;  // v2.9.0: elevacao (rad)
static int         FR_BH_MODE    = 0;      // v2.9.0: 0 = so no End detectado | 1 = qualquer dimensao sem sol (Nether/End) | 2 = sempre (teste)
static float       FR_BH_REFL    = 0.6f;   // v2.9.2: forca do reflexo do buraco negro no chao/agua (0 = desliga)
static float       FR_SPACE_STR  = 1.0f;   // v2.10.0: forca do skybox de espaco no End (0 = ceu original)
static int         FR_STAR_N     = 6;      // v2.10.0: quantidade de estrelas cadentes simultaneas (0 = desliga, max 10)
static float       FR_STAR_BRIGHT = 1.0f;  // v2.10.0: brilho das estrelas cadentes
static float       FR_GOD_STR    = 0.6f;   // v2.12.0: forca dos god rays (0 desliga)
static int         FR_GOD_TAPS   = 20;     // v2.12.0: passos por pixel (8..48)
static float       FR_GOD_RES    = 0.25f;  // v2.12.0: resolucao do alvo (fracao da tela por eixo)
static int         FR_RAIN_SENS  = 50;     // v2.11.1: sensibilidade da deteccao de chuva (1..100)
static int         FR_RAIN_MODE  = 1;      // v2.11.0: respingos de chuva: 0 desliga | 1 auto | 2 sempre
static float       FR_RAIN_STR   = 1.0f;   // v2.11.0: forca dos respingos (0..2)
static float       FR_RES_SCALE  = 0.5f;   // v2.7.0: escala do alvo do reflexo (0.25..1). >= 0.97 = resolucao cheia (caminho antigo, sem passe de composicao)
static float       FR_MAX_DIST   = 0.0f;   // v2.7.0: distancia maxima (blocos) do reflexo; 0 = sem limite
static float       FR_STRENGTH    = 1.0f;   // força geral do reflexo (0..1)
static const float FR_FLOOR_COS   = 0.90f;  // quão "plano pra cima" precisa ser (cos do ângulo)
static const int   FR_MIN_DRAWS_HYST = 4;   // v2.0.1: minimo de draws p/ o FBO que ja foi a cena no frame anterior
static const float FR_FALLBACK_FOV = 70.0f; // FOV usado se não achar a matriz de projeção
static const float FR_NEAR = 0.05f, FR_FAR = 512.0f; // idem

#define TAG "FloorReflect"

// v2.12.5: log tambem em arquivo (<pasta do mod>/config/floorreflect.log). Truncado a cada launch, limite ~256 KB,
// flush a cada linha (sobrevive a crash do processo). Se nao der pra abrir o arquivo, so o logcat.
#include <cstdarg>
static void frLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void frLog(const char* fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, TAG, "%s", buf);
    static std::mutex mx;
    static FILE* fp = nullptr;
    static bool tried = false;
    static size_t bytes = 0;
    std::lock_guard<std::mutex> lk(mx);
    if (!tried) {
        tried = true;
        Dl_info di;
        if (dladdr((void*)&frLog, &di) && di.dli_fname) {
            std::string p = di.dli_fname; size_t sl = p.find_last_of('/');
            if (sl != std::string::npos) {
                std::string d = p.substr(0, sl) + "/config"; mkdir(d.c_str(), 0755);
                fp = fopen((d + "/floorreflect.log").c_str(), "w");
            }
        }
    }
    if (!fp || bytes > 256 * 1024) return;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    int n = fprintf(fp, "[%7.3f] %s\n", ts.tv_sec + ts.tv_nsec / 1e9, buf);
    if (n > 0) bytes += (size_t)n;
    fflush(fp);
}
#define LOGI(...) frLog(__VA_ARGS__)

// ---------------- API do preloader (assinatura inferida dos símbolos do DynamicShadows) ----------------
namespace pl::memory {
enum class HookPriority : int { Highest = 0, High = 100, Normal = 200, Low = 300, Lowest = 400 };
int hook(void* target, void* detour, void** original, HookPriority priority);
int unhook(void* target, void* detour);
}

// ---------------- estado ----------------
struct FboInfo { GLuint fbo = 0, color = 0, depth = 0; int draws = 0, ddraws = 0; };   // ddraws = draws com GL_DEPTH_TEST ligado
static std::unordered_map<GLuint, FboInfo> g_fbo;
static FboInfo  g_fbo0;                 // FBO 0 (default), só pra ter um ponteiro válido
static FboInfo* g_cur = &g_fbo0;
static int      g_dtOn = -1;            // estado do GL_DEPTH_TEST (-1 = ainda não sei)
static int      g_passDraws = 0;        // v2.12.2: draws desde o ultimo glBindFramebuffer do jogo (= draws do render pass atual)
static inline void countDraw();
static void pickProj(); static void pickView();   // v2.0.1 (definidas junto de d_uniMat4)
// v2.0.1: o limiar fixo FR_MIN_DRAWS fazia o reflexo (e as nuvens) sumirem em frames com poucos draws (olhando pro ceu, caverna).
// Agora o FBO que refletiu no frame anterior continua valendo com um minimo bem menor (histerese).
static GLuint   g_lastSceneFbo = 0xFFFFFFFFu;
static int      g_diagN = 0;
// v2.2.1: a agua (translucida) e' desenhada DEPOIS da maior parte da cena. O gatilho "depthOff" (1o glDisable(DEPTH_TEST)) disparava no meio do
// frame em varios angulos, ANTES da agua, e o efeito de agua nao via nada (so "funcionava" olhando pra baixo, onde poucos draws impediam o
// disparo cedo). O clear de profundidade (antes da mao) e' o ultimo momento com o mundo completo: quando ele ja foi visto recentemente,
// os gatilhos antecipados (depthOff, invalidate, bind0) ficam em espera e so o clear (ou o swap, de reserva) dispara.
static int      g_lastClearFrame = -1000;
static const int FR_CLEAR_WINDOW = 10;
static int      g_missFrames = 0;       // frames sem nenhum reflexo (diagnostico no logcat)
static int g_frame = 0;
static inline bool clearPreferred() { return (g_frame - g_lastClearFrame) <= FR_CLEAR_WINDOW; }
static inline bool sceneReady(const FboInfo* f) {
    if (f->ddraws >= FR_MIN_DRAWS) return true;
    return f->fbo == g_lastSceneFbo && f->ddraws >= FR_MIN_DRAWS_HYST;
}
static bool     g_inside = false;       // evita recursão quando nós mesmos chamamos GL
static bool     g_done = false;         // já refletiu neste frame
static bool     g_installed = false;
static bool     g_enabled = true;       // módulo ligado no menu (false = não reflete nada)

struct ProjCand { float p0, p1, A, B; int n; };
static ProjCand g_pc[6]; static int g_pcN = 0;
static float g_P0 = 0, g_P1 = 0, g_A = 0, g_B = 0; static bool g_haveProj = false;
// v1.8.0: rotacao da camera (mundo->view), 3x3 em ordem row-major (R[linha*3+coluna]); d_view = R * d_mundo
struct ViewCand { float r[9]; int n; };
static ViewCand g_vc[8]; static int g_vcN = 0, g_vcSeen = 0, g_lastVbn = 0;
static float g_R[9] = {1,0,0, 0,1,0, 0,0,1}; static bool g_haveView = false; static bool g_projRowMajor = false;

// ---------------- ponteiros originais ----------------
static void (*o_bind)(GLenum, GLuint);
static void (*o_fbTex2D)(GLenum, GLenum, GLenum, GLuint, GLint);
static void (*o_fbRb)(GLenum, GLenum, GLenum, GLuint);
static void (*o_delFbo)(GLsizei, const GLuint*);
static void (*o_drawElems)(GLenum, GLsizei, GLenum, const void*);
static void (*o_drawArrays)(GLenum, GLint, GLsizei);
static void (*o_uniMat4)(GLint, GLsizei, GLboolean, const GLfloat*);
static void (*o_drawElemsInst)(GLenum, GLsizei, GLenum, const void*, GLsizei);
static void (*o_drawArraysInst)(GLenum, GLint, GLsizei, GLsizei);
static void (*o_invalidate)(GLenum, GLsizei, const GLenum*);
static void (*o_disable)(GLenum);
static void (*o_enable)(GLenum);
static void (*o_clear)(GLbitfield);
static void (*o_clearFi)(GLenum, GLint, GLfloat, GLint);
static void (*o_clearFv)(GLenum, GLint, const GLfloat*);
static EGLBoolean (*o_swap)(EGLDisplay, EGLSurface);
static int g_trigA = 0, g_trigB = 0, g_trigC = 0, g_trigD = 0, g_trigE = 0, g_evtLogs = 0;

// ---------------- recursos GL próprios ----------------
static GLuint g_prog, g_vao, g_copyFbo, g_outFbo, g_copyTex, g_sampNear, g_sampLin;
static GLint  g_copyW, g_copyH, g_copyFmt;

struct Locs { GLint color, depth, size, p, ab, params, params2, params3, sky, upTex, fill, fillP, fillOn, leafT, envMode, probe, rot, probeOn, fresPow, noise, cloudA, cloudB, water, cloudStyle, bh, endU, sun, sun2, subMode, sunTex, sunT, sunAxis, cloudTex, cloudTexO, cloudMix, cloudSz, learnK, cloudAge, cloudW, skyFill, rtMode, rtex, rtSize, maxDist, dim, starA, starB, starC, starD, rainU, spaceTex, godU, godTex; };
static GLint g_upTickLoc = -1;                      // v2.8.4
static Locs L, LS, LU, LF, LT;                      // uniforms do programa principal e do programa que atualiza o céu
static GLuint g_fillProg, g_fillTex, g_fillFbo; static GLint g_fillW, g_fillH; static int g_fillState = 0;   // 0 ainda nao testado, 1 ok, -1 falhou
static GLuint g_skyProg, g_skyTex, g_skyFbo, g_upProg, g_upTex[2], g_upFbo[2]; static int g_upIdx = 0;
static const int SKY_BINS = 64, SKY_GX = 32, SKY_GY = 12;
// v1.8.0 probe por direcao
static const int PROBE_W = 512, PROBE_H = 128;
static GLuint g_sunProg, g_sunTex[2], g_sunFbo[2]; static int g_sunIdx = 0; static bool g_sunTrkOK = false; static double g_sunLast = -1.0;
static GLuint g_probeProg, g_probeTex, g_probeFbo, g_sampWrap; static bool g_probeOK = false; static Locs LP;

static const char* kHdr = R"GLSL(#version 300 es
precision highp float;
precision highp int;
// v2.12.5: sanitizacao de saida (Mali: NaN/Inf no reflexo viram quadrados pretos; ver thread da Epic "Broken reflections on Android Mali")
vec3 frSanB(vec3 c, vec3 fb) { return (any(isnan(c)) || any(isinf(c))) ? fb : clamp(c, 0.0, 64.0); }
float frSanA(float a) { return (isnan(a) || isinf(a)) ? 0.0 : clamp(a, 0.0, 1.0); }
)GLSL";
// v1.8.2: textura de ruido voronoi 256x256 (so o canal R; 16 celulas, repete) embutida em base64 - a mesma do pacote de shader
static const char kCloudNoiseB64[] =
    "CxkpOEhYaHiImKi3x9fRxbqvpZyUjYiFg4SGipCYoKq0qqCXj4FzZlpPR0A+QEVLPzUuLTE5RFBebHuFi5OcmY6DeXFqZmRlaG10fYeTn6u4xr"
    "+voJCBcmNURjktJiQoMi0oKC44RVJhb3+Ona28zL6wopWIfHFnX1lWVlheZW55hZGfrKytr7K2vMPL1NjZ0cGyo5SFd2lbT0Q7NjU5QUtXZHJs"
    "Z2VmXlBEOTEuLzZATFpodn51bmlmZmhtc3t/c2hfWFNRUlddWFVUV1xjbHeDj5WIfHFnX1hVVFZbY2x3go+YkIqFgoGChImPl6CqtMDKwLeomI"
    "h4aFhIOCkZCxkiLj1MW2p6ipmpucnVyLuvo5iOhn55dXN0d3uCipOeqZ6TioF6dHFmXFVQTk9SQzUpHx0iLTtJWGd2hpWhnY+Dd2xjXFdUVVhf"
    "Z3F8iJWisL7Ds6SVhnhpXE9EOzU0Ny0hGBkiLz1MW2t7ipqqusnFuKuek4d+dW5pZmZobHN7hZCbqLW8vb7BxsvMycjIyczGuKmajH9yZVpRSk"
    "ZFSE5XYm1kXVhVVllaT0ZAPT9ETFdjcH2Lg314dnZ4fIGDdWhcUklEQUNIUFplZGZqcXmDjpmfk4d9dG1oZWRmanF5go2Vi4J7dnJxcnV6gYmT"
    "nqm1vrOqopmKempbTD0uIhkpLjhFUmBvfo2drLzLzb+ypZiNgnhwamVkZGdtdH2Hk5+TiH1za2VhYGFkYF5dTj4uHxINFyU1RFRkc4OTo5WHeW"
    "xgVk1HREVKUVpmcn+Nm6m4x7iqm41/cmZaUUlEQzcoGAoLGik5SVlpeYiYqLjIzsG1qZ6Ui4N9eHZ2d3uBiZGbprK+y8zOzMbAvLq4uLm8wL6w"
    "opWIfHFnX1lWVVhdZG1iV09IRUZKUVpVT01PU1pjbXmGk5KMiIaGh4uKe21fUkY8NDEzOkRPXGp2en+Hj5mkqZ6UioJ8d3R0dnl/ho+ViX51bW"
    "djYWJmbHN9h5OfrLKnnZSMhn5vYFJFOC4pOD1FT1todoSTobDAz8a3qZyOgnZrYltWVFRYXmdxfIiVin1xZ11WUlBSVl1mXE09LR0NBRMjM0NT"
    "Y3ODk52Of3FjVkpAODQ2O0RPXGl3hpSjs8K/saOViHxxZ15YVEc4KBkLDBoqOUlZaXmJmKi4yMjJwLWqoZiRjIiGhoeLkJedpKy2wMvPxr63sa"
    "2qqKiqrbG2r6Wbkod9dW5oZWVnbHJkV0tBOTY2O0RPW19dXmJocHmEkJygm5iWlpeVhXZnWEk8LyYhJC05R1Vkc4KOlZ2msLSqoJiRi4eEhIWJ"
    "jpSYi35zaF9YU1FSV11mcXyJlqSnm5GHfndyb2hbT0U9OEhMUltlcX6Lmai2xc6/saKUhnhrYFVMRkRFSVFaZnJ/jYFzZ1tQSEJAQkdQWl5PQD"
    "EiFxMbKDZGVWV0hJSYiXpqXE1AMyolJi45RlRicYCQn6++xrmrn5OHfXRtZ1pLPC4iGhojMD5NXGt7i5qqubi4uby/s6ielY2HgoB/gIOIjpaf"
    "qbTAwriwqKKdmpiYmp2iqKWZjoR8dXBtbG5yd3tsXU9BNSsmJy44RVNibW5xdn2GkJqmr6uopqSfkoJyY1NENCYZEhcjMUFQYG9/j5+qs7zAt6"
    "6mn5qWlJSVmJ2ekIJ1aFxSSUNBQ0hQWmZzgI6cnZGFenFpY19eYFtSTEhYW2BocXyIlKGvvcvKuqucjX5wYlVJPzc0NTtET1xpd4Z6a11QRDoz"
    "MDM6RFBdVEY5LSUjKDI+TFppeIeXlYZ2ZldHOCodFRciMD9OXW19jJysvMzCtamek4qCe29gUkQ4LykqMDpGU2Fwf46erKmoqKmssaidkoh/eH"
    "Nwb3BzeYCJk56qtraropqTjoqIiIqOk5qbjoJ4bmZhXVxeY2lyZ1hIOSseFhgiLz5NXWx8gYWLk5ymsbitpJyVkIyBcWFRQTEhEgIPHi4+Tl5u"
    "fo6err7JzcS7tK6poZqVkY6Nj4p7bV9SRjs0MTM6RE9canmHlpSHem5kW1RPTlBVXFtYaGpvdn6Ik56rt8XTxrenmIh5altMPzIpJCYtOUZUY3"
    "KBdGVWSDouJCAkLTlHVlxPRDs1MzY+SFRhb36Mm5SEdGRURDQlFQYMHCw7S1tre4ubq7vLv7KnnJKJgnx1aFtPRT05OT5GUFxpd4WUop2amJia"
    "naKekoZ7cmpkYF9gZGtzfIeToK2qn5WMhX97eXh6foSMkoR4bGFYUU1MT1RcZmVVRTYmFggMGys7SlpqeoqUmqGpsrisoZeOh4F8enJiUkMzJB"
    "cPFCIxQFBfb3+Pn66+ztbJvbGnnZSMhoF+fX+CdmdYSTsvJiEkLTlHVWRzgpKMfnFkWE1FQD5BR09aZmx6foSLlJ6ptcHO1MS0pJWFdWVWRjcp"
    "HBQXIjA/Tl5ufXFhUkIzJBcQFyMyQVFhWlBJRENGTFRfa3eFk6GUhHVlVUU2JhcMEB4tPExcbHyLm6u7w7WonJCFfHNtaGZlW1JMSUlNU1xncn"
    "+NmpOOioiIio2TlYh7b2VcVVBPUVVdZnF9iZekn5OJf3dwa2lpa292foh8bmFVS0M+PD9GT1pmVkY2JxgMDxwsO0tba3uKmqmvt7qtoZWLgXly"
    "bWpqZldIOi0jHiIrN0VUY3KCkaGwwNDNwLOnm5CGfndybm5vc3JjU0M0JhkRFyMyQVBgb3+PhndpW01BNzAuMTlEUF5mdYWTmaGrtcDL19PDs6"
    "OTg3NkVEQ0JBQFDRwsPExcbHxwYFBAMCAQARAgLz9PX2deWFRTVVpha3WBjpujlod3aFhKOy4iHB4nM0FQX29+jp2tvbutn5KFem9mXllWV1pg"
    "W1lZXGFpcn2JlYyEfnp4eHp+hIt/cmVZTkZBP0FHUFpmc4GPnZWJfXJpYVxZWVthaHF8dWZYSz81Li0wOURRXllKOy4iGxwlMkBPXm19jZysvM"
    "CypJeLf3RrY11aWlxdUEQ5MS4xN0FOW2l3hpWltMPRxbeqnZCEenBoYl9eX2RqYVFBMSERAg8eLj5OXm5+joFyY1RFNyshHiMtOkhXYnKCkqKv"
    "t8HL1uLTw7SklIR0ZFRFNSYXDREfLj1NXWx8cWFSQjMkFxAWIzJBUWFwbGdkY2Vpb3eBjJeflo6IfG1fUUQ5MCwtMz1JV2V0gpKhsMC0pZeJfG"
    "9jWVBKRkdLUVtlaWtwd3+Jk4h+dm9raGhrb3Z+eGpcTkI4MS8yOURQXWt6iZiMf3JmXFNMSUlMUltlcXBhUUM1KB8dIi07SVhfUUQ4LyssMjxI"
    "VWRygZCgr7+5qpyOgXRoXlVOS0pNU1pPR0E+QEVOWGRxfo2bqrnFwb6voZSGem5jWlNPTlBVXGJSQzMkFw8VIjFAUF9vf49/b19PQDAhFA4XJD"
    "NDU2FxgZGhscHO1+Ll1cW1ppaGd2dYSTstIhwfKDRCUWBvf3RlVkc6LSMgIy05R1VkdHt2c3N0eH6FjpedkoiAeXNwZ1pPRj87PEFJVGBteomX"
    "prW+rp+QgnNmWU1COzc3PERPW2h2f4WNlYh8cmhhW1hYW2BocXNkVUY4LCIfIy06SFZldYSThXdpXFBFPjk5PUVPW2htXU0+Lh8SDRclNURUZF"
    "pPRT47O0BIUl5reYeWpbTCs6SVh3lrXlJHPzs6PkVPW1VQTlBUW2RveoeUorC8trKuqZqMfnBjV01FPz5ARk9aV0g6LSMeIis3RVRjcoKOfm5e"
    "Tj4uHg4CEiIxQVFjc4KSorLC0uHu59jIuKmainttXlFEOTAsLjQ+SlhmdIN6a11QRDkyLzI5Q09canmIhoODhIeMk5ufkod8cmpkYF9hXFROS0"
    "xQV2BqdoOQnqy7uqqbi3xtXlBCNiwnJy44RVNhcH+MkYx+cmZbUkxISExSW2VwYFBBMSIVDxckM0JSYnGBjn9wYVNFOS8pKS84RFJgbFxMPC0d"
    "DQUUIzNDU2NlW1NNSktPVV5pdYKPnau5vq+fkIFyY1VHOzErKi84RFFfYF5fY2lxeoWRnaq1rqein5yVhndoWk1BNzAuMTlEUF1QRDkyLjE3Qk"
    "5baXiGj39vYFBBMSMXEhkmNERTZ3aFlaS0xNPj8+vbzL2un5CCdGdaT0Y/PD1CSlVhbnuJgXNmWlBHQT9BR09aZnKAjpWTk5SXm6Gjloh8cGVc"
    "VVFPUVZdXVtcX2VtdoGNmaa0wrenl4h4aFlKOywgFxgiLz5NXGx4fYOEdmhbT0U9OTk9RU9baF9PPy8fDwERITFBUWBwgIp7a1xMPi8jGhoiLj"
    "xLWmVeTz8wIhcUGyg3RlVlcmliXVpbXmRrdYCLmKWywLurnIx8bV1OPzElHBsiLjxKWWlub3J3foeRnKexqJ+Yk4+NjIFyYlNFNyohHiMtOkhX"
    "Wk9HQT5ARU5YZHF/jZKCc2RVRzktJCImLzxJWG18ipmouMfX5vbv4NHDtKaYin1xZlxUTkxNUVhha3eEkYl9cWZdVlFPUVVcZnB8iZako6Okpq"
    "qrnI6AcmVZT0dBP0FHUFpmbG90eoONl6OvvMa2ppaGdmZWRjcnFwkLGio6SllmaW51fm9hUkU5LykpLzhEUmBgUUEyIxcRGCU0Q1JicoGIeWlZ"
    "STkpGgwLGSg4SFJWXVRGOS0lIygyPkxaaXh3cGxqa21yeYKLlqKuu8i6qpqKempaSzsrHA4MGCc3RlZaYGhxfIiUnaewpZuSioR/fXx+bl9PPz"
    "AhFA4XJTRDU2NcVVBOUFRbZG96h5SWh3lqXE9EOjMxNDxGUl91g5Gfrr3M2+r59ebYybuuoJOHfHJpY15cXWBmbneCjpqTh3xza2VhX2FkanJ8"
    "h5KfrLOztLa1ppeIeWpcT0M5Mi8yOURQXWt6gomQmaOuusbBtqaWhnZmV0c3JxgLDhsrOkpWVllfZ3FrW0w9LyIaGSIuPUtbZFVHOS0kISUuO0"
    "hXZnWEiHhpWUk5KRoLChgoOEFCSFBaT0Q7NTM3PkhUYm9+hYB8ent9gYePmKKtuMTJuaqainpqWko6KhsMCBcmNkZHS1JbZXF+jJqopZmOhHx1"
    "cG1sbm5eTj4uHg4DEiIyQlJiamRgXl9jaXF6hZGdnI6Ac2ZaUEhDQURJUlxof4uZprTD0eDv/vvt39HEtqqek4h/d3JubGxvdHuEjpiknpOJgH"
    "l0cG9wdHmAiZKdqbXCwsPBsqKSg3NkVUc5LCMfIy06SFZldISTnqavusW/taujmIh5aVpLPC4iGhskMT9JRkZKUVtlaFhIOSkaDAsZKDhIWGhd"
    "UEQ6MzE0O0VRXmx7iYp6a1tMPS8iGRghLjQxMzpEUFpRSURDRkxUX2t4hZOPjIqKjZCWnaWuuMPLyrurm4t8bFxNPi8iGBcfLDo3NzxET1todo"
    "STopuOgnhuZmFdXF5jX1BAMSMXEhkmNURUY3Nzb25vcnh/h5Gcp6OWiXxxZl5XU1FTWF9oc4qVoq+8ytjm9fbx7efazcC0qZ+VjYaBfXx8f4OJ"
    "kZqkr6mflo6Ig4B/gIOIjpafqbS/zNLPv6+gkIBwYFFBMiMWDxckM0JSYXGBkaGwvMa/s6ielY2HfW5gUUQ4LyorMTtCOjY3PERPW2hYSDkpGQ"
    "sLGSg4SFhoZlpQSEJBQ0hRW2d0gpCOfm9hUkU4LigoLi4lISQtOUdVXlhUU1VaYmt2gY6bnpuampygpaiqrbG2vcW9rp6Pf3BhU0U4LicmLDUt"
    "JyguOEVSYXB/jp2ShHhsYVhRTUxPVFxVRjktJSImMDxKWGd3gn9+f4KGjZSdp7Ksn5OHfXNsZmJhY2dtdX+VoKy4xdLg7u7o4t7a2NfLwLWro5"
    "uVkI2MjI6SlJiepa22rKSdl5OQj5CTl5ykqK2zu8PNz7+vn49/b19PPy8fDwEQIDBAUGBwgJCgsMDBtaidkoh/eHNwZ1tPRT46Oj9CNSwmJy44"
    "RVNhW0w9LyIZGSEuPEtbanFmXVZSUVJXXmdyfoqYk4R2aFtPRDw4ODQlGBEXIzJBUGBnZGNlaW94gYyYpK6rqKKdmpiYmp2iqK+4wbKjlIV3aV"
    "tPRDw3NjotIBgZIi89TFxre4qYinxuYVVLQz48P0ZPWk9EOjQyNTxGU2BufIuPjo+RlZuiqrO5tamek4mBenVycXN2fIOLoqy3ws7b6Ojg2dPO"
    "ysjHx8jCt6yimZGKhYKBgoWJj5egqrSyq6aioJqWk5KTlZmepa22wMu/sKCQgHBhUUEyIxcQFyQzQlJicYGRobHAuauekoZ7cmpkYF9gW1NNSk"
    "pJOiwfFxgiLz5NXGBSRTguKCguOERSYG99c2tlYmBiZmx0foiUoZqMfnFlW1JLSEExIREBDx8vP09fb3RzdXh+hY6Yo66sopqTjoqIiIqOk5qi"
    "q7W3qZqMf3JlW1FKRkY3JxgKCxopOUlZaXmJk4R1ZlhLPzUuLTA5RFFaUEhDQkRKU11pdoORn56fn52cnaCkqrG0qqCXj4mFgoGChYqRma+4wM"
    "XM09va0srEv7u4t7e4uKyglYuDfHZzcXJ1eoGKk56pta2jmpKMh4OCg4WKkJegqrTAwbKik4N0ZFZHOS0kICQuOkhWZXWElKOzv7GjlYh7cGVc"
    "VVBPUVVdXFlWRjYmFwgMGyo6SlpoW09EPTg4PERPWmh1hIF6dXFwcnV7goqUn6uilIh8cWhgWlJCMyQXDxUiMUFQYHB/g4SIjZObpK6qn5WMhX"
    "97eXh6foSMlJ6ptbCilYh8cWdfWVZHNygZCw0aKjpJWWl5iY9/cGFRQzUoHx0iLTtJWF5XU1JUWGBpdH+MmaCZk4+NjI2QlZujrLWtpZ6YlJKR"
    "kpWZn6aqrbG3vcXOzcS8tbCrqKenqayilYp/dW1nY2FiZmxzfYeTn6yhl42EfXd0cnN2e4KKk56ptcK1ppeIeWtdUEQ6MzAzOkRQXmx6iZintr"
    "mrnI1/cmVZT0ZBP0FHUFpmVkY3JxgMDhwrO0paamVbUktISEtSWmVxfouPiYSBgIGEiZCYoau2q56TiH51b2VWSDotIx8iLDhGVWRzgpKUl5yh"
    "qbGsn5OJf3dwa2lpa292foiTnqq3q56Th311bmlaSzwuIhoaIzA+TVxse4uNfW1dTT4uHxINFyU1RFRkZmNiY2dudn+KlpuSioR/fXx+gYaNlZ"
    "+ptLOtp6SioaKkqKmomp2iqK+4wcC3rqehnJmXl5mcmYt/c2hfWFNRU1deZnF8iZajl4uAd25oZGJjZmx0fYeTn6y5uqudjoBzZlpQSEJAQkhQ"
    "W2d0gY+erLu1pZaHeGpcT0I4MS8yOURQXVlKPC4iGxwlMT9OXW1xaGBbWFhbYGhxfIeUnZiUkZCRlJiepa63t6yhl46HgHprXVBEOTIvMThCTl"
    "xqeIeWpKersLewopWJfXJpYVxZWVthaHF8iJShr7WpnpSLg31uYFJEOC8pKjA6RlNicH+OjHxsXEw8LR0NBRQjM0NTY3NycnN3fIOMlpmOhHx1"
    "cG1sbnJ4f4iTnqq2vLezsKmjnpqZmIqOk5qiq7W0qqGYkoyJh4eJjZGDdWhcUkpEQUNIUFpmcoCOmo2AdGpgWVRSU1deZ3F8iZajsb2ypJaJfH"
    "FmXVZSUFJWXmdxfYqXpbPBsaKSgnNkVUY4LCMfIy06SFZfUUQ4LyorMTtHVWNyfnZvamhoam91foeSnqqno6GgoaSnrbO7uq2hlYqBeHJtamZa"
    "UEdBP0FGTlllcn+NnKq2ur+3qJqMf3JmXFNMSUlMUltlcX6Lmae2taqhmJGDdWhbT0U9OTo+RlBcaXeFlI1+bl5PPzAiFxQbKDdGVWV1goKDho"
    "uRmZuOg3huZmFdXF5janJ8h5Ogrbu2rKOblI6LiYl7f4SMlJ6pqJ2Ti4N9eXd3eX6EfG1fUkY8NTEzOkRPXGp5h5KEd2peU0tFQkRJUFpmcoCN"
    "nKqyp5ySiYJ8c2tlYWBiZWx0fYiUoK27v6+fj4BwYFBBMSMVDxckM0JSYltPRT46Oz9HUl5reIeEfnp4eHp+hIuUnqm0trOxsLGzt7zCwLKkl4"
    "p/dGtjXVpaXF1VUE9QVVxlb3uIlaOxv8S/saKThXdpXFBGPjk5PUVPW2h1hJKhsL+3rqeZi35xZVtSTElJTVNcZ3N/jZuQgXJjVEY5LSUjKDI+"
    "TFppeIiRk5WaoKCShHhsYVhRTUxPVFxmcX2Kl6W0qp+WjYV/e3l5a3B2foiTnp2Sh311bmpnZ2pvdXZnWEo8LyYiJC05R1Vkc4KMfW5gU0c9Nj"
    "I0OkRPXGp4h5alqJyQhXxzbWhmZmlucXV6gYqUnqq2w76un49/b19PPy8fDwERITFBUWBlW1NNSkpOVV5odIGOko2Jh4eJjZKZoaq0v8bDwcDB"
    "w8bLx7mqnI6BdGheVU5KSk1TW2BfYGRqcnuGkp6ruby2sKydjn9wYVNGOS8pKS84RFJgb36NnKy7saabkYiBe3FoYVxZWVxiaXN9iZajlYZ4aV"
    "xPRDs1Mzc+SFRib36NnKKlqaeZinxuYVVLQz48P0ZPWmd0gpCfrJ+UiX93cGtpaVxhaHF8iJSTh3twZ2BaV1daYGhxY1NENSYZEhcjMUFQYG9/"
    "h3doWUs9MScjJS05RlRjcoKRoZ+ShXlvZV5ZVlZaX2dxfIiVoKq1wcy/r5+QgHBgUUEyIxcRGCUzQ1JicmlhXFpaXWNrdH+Ll6GcmZeXmZyhp6"
    "+3wcvV0tHQ0dPW0cKzpJWHeGteUkc/Ozo+RU9bZ3BzeH+IkpyotLeup6GcmYp7a1xMPi8jGhoiLjxLWmp5iZmotKebj4R7c2xoZWZpaWlscHd/"
    "iZSgqpuNf3JmWlFJRENGTFRfa3iFk6GwtbKik4R1ZlhLPzUuLTA5RFBebXuKmaOWiX1zaWJcWVlMUltlcX6Li31wZVpRS0hIS1JbZWFRQTEiEg"
    "IOHi4+Tl5ufoN0ZFRFNicaExcjMUBPX29+jp6XiXxvY1hQSUZHS1FbZXJ+jJqiq7XAwbKikoNzZFVHOS0kISUuO0hXZnV3cGxqam1yeIGLlaGt"
    "rKmnp6mssLa9xM3X4eLh4OHi3c2+rp+QgHJjVUc7MSsqLzhEUV9ufYeNlZ6os7SqoZmSjYmHeWlZSTkpGgwLGSg4SFdnd4eXp6yekYR5bmVdWF"
    "ZWWV9ncXyFjZagqrGjlYh8cWdeWFRTVVpia3WBjpupt76un49/cGFRQzUoHx0iLTtJWGd2hpabjX9zZ1xTTUlJPUVPW2h1g4N1Z1pORDw4ODxE"
    "T1tiU0MzJBcOFCEwQE9fb3+CcmJSQjIjEwQOHS09TV1tfY2dkIJzZVhMQjo2NzxET1todoWNlZ+ptMC1ppeIeWtdUEQ6MzEzO0VRXmx6hX98en"
    "p8gYeOl6GsuLu5t7e5u7/Ey9La5O3y8PDx6tvLu6ucjHxtXU4/MSUcGyIuPEpaaXiIlZmepa2onpSLg315d3dpWUk5KRoLChgoOEdXZ3eHl6ek"
    "loh7bmJYT0lGRkpRW2Vyf4yaqba5rJ+Th310bWdkY2Vpb3iBjJiksb+8rJ2NfW1dTT4uHxINFyU1RFRkdIOTlIV3aVxQRj45OS84RFJgbn19bm"
    "BRRDguKCguOEVSYVdIOi0jHiErN0VUY3KBg3NjU0Q0JRcOEyAvP05ebn6Nmot8bV5QQjYsJycuOEVTYXB3f4iTnqq3uqudjoBzZlpQSEJBQ0hR"
    "W2d0gpCPi4qKjJCVnKStuMLLyMfHyMvP09ng6O/s6+vr7enZybqqmop6alpKOyscDgwYJzdGVmZ2g4aKkJegnpKHfXVuamdoaltMPS8iGRghLj"
    "xLWml5iZiono+Bc2VYTEE6NjY8RE9baXeFlKOywbWpnpOKgnt2dHN1eH6FjpijrrrHvKycjHxsXEw8LR0NBRQjM0NTY3ODk45/cGJTRjowKiki"
    "LjxLWmp5eWpaSzwuIRgZIi89TFteUEQ5MS4wN0FNW2l3hoV2ZldJOi0jHSApNkRSYnGAkJeIeGhZSTosHxcYIi8+TVxiaXJ8h5SgrruypJaJfH"
    "FmXVZSUVJXXmdyfoqXnpuampyfpKqyusTO2djX19ja3uLo5+Pf3Nvb3N7h2cm5qZmKempaSjoqGwwIFyY2RlZmcnN2e4KKk5SHe3FnYFpYWFtg"
    "UkU4LigoLjdEUV9ufYycqZqKe2xdT0E1KyYnLjhFU2Fwf4+err3AtKqgmJCKhoODhIiNk5ukrrnFzb2tnY1+bl5PPzAiFxQbKDdGVWV1hJSLe2"
    "tcTT4wIxoaGSg4R1dnd3dnV0g4KBgKCxopOUlZZlpPR0E+QEVNWGRxfoyKe2xeUEQ5MS0vNkBMWWd2hZSWhnZmVkY2JxcJDBoqOkpOVFxmcX2K"
    "mKa0uqyfk4d9c2tlYmBiZmx0foiUoa6rqaqrrrO5wMjLzM7R1tvi6u3l3tjTz83Ly8zO0dbKu6ubi3tsXE0+LyIYFx8sOklYZGJjZ2x0fYeLfX"
    "FlWlFLSEhLUltPRDw4ODxETlpndYOSoKaXh3doWEk6Kx8WGCIvPk1dbHyLm6u7y8C2raWfmZaTk5SXnKGpsbrF0M+/sKCQgXJjVEY5LSUjKDI+"
    "TFppeIiXiXlpWUk5KhoNCxgoN0dXZ3d3Z1dIOCgZCwwaKTlJWWlmXFVQTk9UW2RueoeUkIJ0Z1pPRkA9P0RMVmJvfYualoZ2ZlZHNycYDA4bKz"
    "o8P0ZPWmd0gpGfrr22qZ6TiYF6dXFwcnV6goqUn6u3u7m6u77CwL27u7y+wsfN1Nzg19DJxMC9u7u8vsLHzb2tno9/cGFTRTguJyYsNkJPWVVT"
    "VFdeZ3F8g3VnWk5EPDg4PERPW1JLSEdLUVpkcH2KmKellYV1ZVZGNiYWCAwbKzpKWmp6ipqqusrNw7u0rqmlo6Okp6uwt7/H0dvSw7OklYZ4al"
    "xPRDs1Mzc+SFRib36MmIl5aVlJOSkaCwohLTtKWml5eWpaSzwuIhoaIy89TFxrcmpkYF5fY2lxeoWRnZeKfXFmXFRPTU5SWWJteYWToZiIeWla"
    "SzwuIhobJDEtLDA5RFFfbXyLmqm5wLSpoJePiYSBgIGEiZCXoau1wcrJycG7tbCtq6usr7O4vsbO08rCu7WwraurrK+zuL7BsqOUhXZpW09EPD"
    "c2OkJMVEtFQ0RJUFpmcn1uYFFEOC4oKC44RVJgWldXWl9ncHuHk6CupZWGdmZWRjYnGAwPHCs7S1tqeoqaqrrK2tHJwr24tbOztLa6v8XM1NjX"
    "y7+0qpuNf3JmWlBJRENGTFRfa3iFk5qKe2tcTD0vIhkYLTdDUV9ufX5vYFJEOC8pKS85RVNhcH95c29ub3J3foeRm6egk4d8cmpjX11eYmdveY"
    "SPnKmbjH1uX1FEOC8qKzEnHhwiLjtJWGh3h5amtsbAtq2knZiUkZCRlJiepa63wczQxry0rKahnZubnJ+jqbC4wsa8tKymoZ2bm5yfo6mwuLeo"
    "mox/cmVbUUpGRklPVEg9NjM0OkRPXGp4alpLPC4hGRkiLz1MW2pnZ2ludX2Hkp2qtqeXiHhpWUo8LiIbHCUyQE9ebX2MnKy7y9PS09HMyMXDw8"
    "TGyc7PzMnIyMC0qZ6Ui4R8cWdeWFRTVVpia3WBjpudjn9wYVJFOC4oKDtDTlpndHt2cmhbT0U9OTk9RVBcaXaFh4J/fn+BhoyUnaeyqp6TiYB4"
    "cm9tbnF2fYWPmqavoJKDdWdbT0U+OjotHhAMFyY1RVVldYSUpLTEzMO6s6yno6GgoaSnrbO7vsDDxLmvpp6XkY6Li4yQlJuiq7W6r6ael5KOi4"
    "uMkJSboqu1sKKViHxxZ19aVlZYWUs9MScjJS05RlRjcmdYSDgoGQsLGSk5SVhod3d5fYOKk52otLqqm4x9bl9RRDgvKysyPEhVY3KBkJ+vvsXD"
    "wsPEx8zR09PT08zFwLy5uLi3qp6Sh351b2poaGdkY2Vpb3iBjJikopOEdmhbT0Q8ODdKUVpkcHVtZ2NhYltSTElJTFNcZnJ/jJaSj46OkZWboq"
    "qwtrSpn5aNh4J+fX6AhYuTnKaxtaeZi35xZVtTTUo8LBwMBhUlNERUZHSElKS0xMvMyMG7trOxsLGzs6+tra6wtLmuo5mQiIJ+e3t9gIaNlZ+p"
    "rqOZkImCfnx7fYCGjZWfqbSrnpOHfnVuaWZmZFVFNicbExcjMUBPX25oWEg4KBkLDBopOUlYaHiHiYySmKCqtL++r6CRg3VnW09FPjo7QEhSXm"
    "t5h5aks7q2s7Kztbi8wsnRzsW+t7GtqqioqaGUh3xxZ2BaWFhbYGhxeH6FjpijrqiajH5xZVtSS0dHWl9ncHNoX1hTUVNXXVtZWVxhaXJ9iZWi"
    "oZ+enZmYmJmdoaivtayjnJaRjo2NkJSaoamyubyuoZSIfHJoYVxOPzAiFxUdKjhHV2Z2hZWltbu7vL/Cx8bDv7evqaOgnp2eoaWqo5eMg3pzbm"
    "xrbXF3f4iTnqOXjYN6dG9sa21xd3+Ik56qtamelIuDfXh2cmJTQzMjEwQNHS09TV1taltLPC4iGRoiLz1MW2t6ipicoKeutsDKxLWmmIt9cWVb"
    "U01KS09VXml1gY+cq7CqpqSjo6WprbS7w8K4sKiinZqYmJqZi35xZVpSS0hIS1JbZXF+jJmkrrmvopSIfHFoYFpXV2ludHVoXFJJREFDSFBaZm"
    "lrcHZ/iZOfq6GZko2KiIiKjZKZoau1saqloZ6dnZ+dnZ6gpaqxrKGXj4d+dnBiVEY5LiYlKjNATVxqeYmYqK2sq6yvs7i/vbKpoZqUkI6NjpGW"
    "nJmMgXZtZV9cW11iaXJ8h5SZjYF2bWVfXFtdYmlyfIeUoK61qqGYkYyIg3NjVEQ0JRcNEyAvPk5ebm9gUkQ4LykpLzlFU2Fwf46dq7C1vMTN1s"
    "q8rqGUh3xyaWFdWlteY2t1f4uXpaihm5eUk5OVmZ+lrba1q6Kak46KiIiKjoR1Z1pORDw4OD1ET1todoSTorHAuKuek4h+dW5qZ2d5fXttX1JG"
    "PDQxMzpET1xqeX+FjJWfqZ6Ui4R+enh4en6Ei5SeqbW5sqmgmZSQjY2OkZaco6GWi4F5cm1qaVxPRDs1NDhASlZjcX+OnaGenJudn6SpsLGmnJ"
    "OLhYF+fX6Ch46Qg3ZqYFdQTEtOU1xmcX2KkIN2amBXUExLTlRcZnF9ipimtLeup6CblYZ2Z1dJOi0jHSApNkRSYXF1aFtPRT05OT1FT1todoST"
    "orG/xMrS2uDSxLeqnpOIf3dwbGpqbXJ5gYuWoaSbk4yHhIODhoqQl6Cqqp+VjIV/enh4en5+b2BSRDguKCguOEVSYG9+jZ2svLmtopiPiIF9eX"
    "d3cXd2Z1hJPC8mISQtOUdVZHOCkpqiq56SiH52b2poaGpvdn6Ik56rsaack4uFgH59foKHjZaXi390a2NeW1pcWlFJRURHTVZgbHmGlJeSjoyL"
    "jZCVm6OmmpCGfXZxbm1vcniAiHptYFRJQTw7P0ZPWmd0gol6bWBUSUE8Oz9GT1pndIKRn669sqedlIyGe2xeUEQ5MS0vNkBMWWd2fnFlW1JMSU"
    "lMU1tmcn+Mmqi3xdPZ4Ofl2Mu/s6ielYyFf3x6en2Bh4+XoaKXjYV9eHRzc3Z7goqTnp+TiH92cGtoaGtvdmpaSzwuIRkZIi89TFtreoqaqbmu"
    "opaMgnlzbmtqbGJpcmNTRDQmGRIXIzFBUGBvf4+fr6GUiHxxaGBbWFhbYGhxfIiUoaaaj4V9dnFubW5yeICJj4F0aV5VTktKTVNbWFVUV1xjbH"
    "eDj5GJg358e32Aho2VnJCEeXBoYl5dX2NqcnxzZVdJPTMtKzA5RFFfbXyCdGVXST0zLSwwOURRX218i5qps6ebkYd+d3JvZ1pPRkA9PkRMVmJv"
    "fYh8cWhgW1hYW2Focn2IlaKwvcza5+7q3M/Btaidkoh/eHNwb3BzeYCJk56XjIF3b2llY2RnbHR9h5OViH1yaWFbWVhbYWhoWEg4KBkLCxkpOU"
    "hYaHiImKizpZiMgHVsZF5bW11TW2ZhUUExIRICDh4uPk5ebn6OnqeZi35xZVtSTEhITFJbZXF+i5mcj4N5b2dhXl1fY2pyfId5a15SSEA7Oj5F"
    "T1tlZGZqcXmDjY2De3RvbGttcXd/iJOGeW1jWlNOTU9VXGZxbl9QQTMnHhwiLjtKWWh3fm9fUEEzJx4cIi47Sllod4eWpqqdkYV6cWljX15gXF"
    "RPTU5SWWJteYWSiH52b2toaGtwdn+Ik5+ruMXT4e/y49XHuauekoZ7cmpkYF9gZGtzfIeTjYF1amFaVVNUWF5ncXyIjH9yZlxTTElJTFJbZVhI"
    "OCgZCwwaKTlIWGh4iJioq52PgnVpX1ZPS0tNRU9aYlNDMyQXDhQiMEBPX29/j56hkoR2aFtPRT04OD1FT1todoSTk4V5bWJZUk5NT1RcZnF9cm"
    "NVSDwyKyovOERRX252eX+Gj42Bd21lYFxcXmJpcnyHfXBjV0xEPz1ARk9aZmxcTDwtHhAMFyY2RVVldXxsXEw8LR4QDBcmNkVVZXWElKSilId6"
    "bmRbVE9OUFVcX11eYWdveYOPm5SMhH56eHh6f4SMlZ+qtcHO2+n37N3OwLGjlYh7cGVcVVBPUVVdZnF9iYV3al9US0ZDRElQWmZyf4V2aVxQRT"
    "05OT1FT1tbSz0uIhkaIi89TFtreoqaqKWWiHlsX1NIQDw7PjhEUV9XSDotIx4iKzdFVGNygpGhnY1+b2BSRTguKSkuOEVSYG9+i4t9b2JWTEQ/"
    "PUBGT1pndG1eTkAyJRwbIi48SllpeIiOlJGDd2tgV1BMTE5UXGZxfXZoWkxANi8tMTlEUF5nW0s7KxwMBhUlNURUZHR7a1tLOywcDAYVJTREVG"
    "R0hJSkm4x+cWRYTUVAPkFHT1pmbnF2fYWPmqWhmZONioiHh4mNkpmhqrXAy9fk8efYybqrnI1/cmVZT0ZBP0FHUFpmc4F9b2FUSD42MzU6RE9c"
    "anh/cGFTRTkvKSkvOERSYFJEOC8pKS85RVJhb36Om5iWkYFzZFZIPDIsKzAuO0pZXVBEOTEuMDdBTVtpd4aVpJmKempbTD0uIhkZIi49TFtqeH"
    "yCdmdZTEA2Ly0xOURQXmxqW0s7KxwODBgnNkZWZnaGlZeJe21gVEpCPTw/Rk9aZ3RxYlNENiogHiMtOkhRWl1OPzAiFxUdKjhHV2Z2fW1dTj8w"
    "IhcVHSo4R1dmdoaVpJWGd2lbTUE3MC4xOURQXmx6hYuSm6WpnpSLhH56eHh6foSLlJ6ptcHO2+Tc1MS1pZaHeGpcT0M4MS8yOURQXWt6eGlaSz"
    "4xKCMlLTlGVGNyemtbTD0vIhoaIi48S1tbT0U9OTk9RU9baHaEkYyIh4d9bl5PQDImHRsiJzZGVlxaT0dBPkBFTVhkcX6Mm6iYiHhoWEg4KRkL"
    "CxkpOEhYZWhtdHFhUkQ2KSAdIy06SVdnalpKOiobDAgWJjZGVmV1hZWSg3RlV0o+NC0sMDlEUV9tbl5OPy8gEw4XJTQ7RE9bU0Y5LiYlKjRATV"
    "xreoBxYlRGOS4mJSozQE1canqJmKGRgXJjVEU3KyEeIy06SFdmdYWUoKiqnpKHfnVvamhoam92foiTnqu4xdPXzsa/saKSgnNkVUY4LCMfIy06"
    "SFZldXRlVUY2KBsTFyIxQE9ebnhoWUk5KRoMCxkoOEhYZVtSTEhITFJbZnJ+ioJ9eXd3eWtbSzwsHQ8MGCU1RUpNU1tVUE5PVFtkbnqHlKKomI"
    "h4aFhIOCkZCwsZKThIVVVZX2duXk4/LyATDhclNERTY2xcTT4vIhgWHys6SVhod4eXjn5vYFBCNCceHCItO0lYaG1dTT0tHg4DEyInLjhFU1xP"
    "RDs2NThASlZjcX+Gd2lcT0Q7NjQ4QEpWY3F/jp2ejn9vX09AMCEUDhckNENTYnKCkqKvoZSHfHFoYFtYWFtgaHF8iJShr73Ly8G4saqfj4BwYF"
    "BBMSMVDxckM0JSYnFzY1NDMyMTBA0dLT1NXWx4aFhJOSkaCwsZKDhIWGdoYFtYWFthaHJ8hnx0bmlnZ2pqW0s7KxsMBxYrOTs6PkVPW2BeX2Np"
    "cXqFkZ2qqZmKempbTD0uIhkZIi89SEVFSlFaZl1NPS0dDgQTIzNCUmJwYVNFOC4nJis1QU9dbHuKjox8bFxMPS0eEQwXJjVFVWRvX09AMSMXEx"
    "oWGCIvPk1dWlFKRURHTVZhbHmFfnhyZlpRSkVER01WYGx5h5Wjno5+bl5OPi4eDgISIjJBUWFxgZGhp5mLfnFlWlJLSEhLUltlcX6Lmai2xb60"
    "q6Oclo9/b19PPy8fDwERITFBUGBwc2RURDUlFw0SHy4+Tl1temtbTD0vIhkZIS48S1pqdm9raGhrb3Z+hnpwZl9aV1daYF1NPjAiGBYeNDErKi"
    "84RFFfbm9yd36HkZyntKydjX5vYFJFOC4pKS84QDk1NjtET1xfT0AxIxcTGic2RVRkdGlbT0Q8NjY6QUxYZXOBg398e2tcTDwsHAwGFSQ0RFRk"
    "cmNVRjktJSIWCAwbKztKWmdfWVVUV1xjbHeBeHBpZWNkX1lVVFdcY2x3g4+dqp+Pf29gUEExIxcSGSY1RFNjc4KSoqGShHVoWk9EPDg4PURPW2"
    "h2hJOisb6zqJ6VjYeCf3BgUUEyIxcRGCUzQ1JicnZnWEk6LSIdHyk1Q1JhcH5vYVJFOC4oKC44RFFgbn1+enh4en6EinxwZFlRSkdHS1JbU0U4"
    "LiclKzElHBsiLjxKWWl4goaMlJ2nsr6woZKEdmhbT0U9ODg9QDQqJSYuOUVTYlRGOS0lIycxPUtZaHdyZVtRSkZGSU9YYm57e3RvbGxtXk4/MC"
    "IXFRwpOEdWZnVqXE9EOjQnGAwPHCw7S1trbWhlZGZrcXmBdmtiWlVTVFheZWRmanF5g46ZprGhkoJzZFVHOS0kIiYvPEpYZ3aFlaWcjX5vYFJE"
    "OC4oKC44RVJgb36Nnay0qJyRiH94c3BvZFVHOS0kISUuO0hXZnV7bF5QRDkxLS41P0tZZ3WEdmhbT0Q8ODg8RE5aZ3WDjYqIiIqMkIJ0ZllNQz"
    "s3NzxET1tPRDs2NTkrHA4MGCc3RlZmdoaVm6KqtL7FtqiZi35xZVtSTEhISDkqHRUYIjA+Tl1cT0Q6NDM2PUdTYW59fHFnX1lWVlhdZW55d21m"
    "YFxcXmJURjktJiQpMz9NW2p5cmZaUEg7LiIbHCUyQE9ebXx3dXR2en+FeGtfVUxGQ0RJUVpmcnp/h4+ZpLCvpZaHeWpcT0Q6NDI1PEZSX218ip"
    "mVkol6altLPC4hGRkiLz1MW2t6ipmpq56RhntxamNgX2BdUEQ6MzEzO0VRXmx6gnRnWk9GQD0+Q0tWYm98in5xZVtSS0hIS1FaZXF9i4mCfnx7"
    "fYB9bl9RQzctJyguOEVSWlFKRkU7KhsMCBcmNkZWZnaFlaWwuMDKy72voZSIfHFoYFtYVUU1JRUHDBsrO0tbZlpQSURCRUtTXmp3hId9dW5pZm"
    "VobHN7d2tgV1FNTE5UXE9EOzU0OD9KVmNxf3xxZl5RRDgvKywyPEhWZHKBh4WEhomNfnBiVUk+NzM1O0RPXGl4hpWdprCtopiPiIByZlpQSENB"
    "REpSXWh1g5GLhoOBeGhYSDgoGQsLGSk5SFhoeIiYqKOViHtvZVxUUE9QVVpQSEJBQ0hRW2d0gop9cWZcVE9NTlJZYmx4hZKIfHFoYFtYWFpgZ3"
    "F7h4N6c29sa21xd2laSjstIBgZIi89TFxfWVZKOi8iGBcfLDpJWGh3h5entsbO19PFt6uek4h+dm9qZVVFNiYYDBAdLDxMW2tnXldTUlRZYWp0"
    "gI2Ui4N9eHZ1d3uBe21gVEpCPTw/Rk9aUUlFREdNVmBseYaHfXRnWk9FPjs7QEhSXmt5h5aUlJWXiHhpWkw+MigkJi05RlRjcoGQoK+vopeMgn"
    "pzbmtmXldTUVNYX2hzf4uDfHZzcXJoWEg4KBkLDBopOUhYaHiImKicjX9xZVlORkA/QUdPWlZSUFJXXmdyfoqTh3xyamNeXV1hZ294g4+bk4h+"
    "dW9qZ2dqbnV9h4F2bWVfXFtdYmlnV0c3JxgKCxoqOUlZaWhcTT44LicmLDVCT15se4uaqbnJ2OTbzsG1qZ6Ui4R+eGhZSjsuIhsdJjNBUF9udG"
    "xnY2JkaG53gIuVi4J7dnJxcnV6gXRmV0o+NC0sMDlEUV5YVVRWW2Nsd4KPk4p9cWVbU01KS09WXml1go+dpKSklIR1ZVVGNygcFBciMD9PXm59"
    "jZ2tpZiMgHVsZF9bW11iYmFjZ211f4p/dm1nY2JjZltLPS4iGRoiLz1MW2t6ipqllod4alxOQjgxLzI5RFBdYmBiZmx0foiUmI+If3hybmxtcH"
    "V8hY+ZpZ6Ui4R+end3eX2Di4N2amBXUExLTlRcZldHNygZCw0bKjpJWWlwYVNFRDw3NjpCTFhlc4GQn669zNzr4dTHu7Clm5KKhHxtX1FEOTAr"
    "LDM9SVZkc4J7dnNydHd9hI2ViX51bWZiYWJma3NvYFFCNCceHCItO0lYZ2RkZmpxeYKNmaCUh3xyaWJdWlteZGt1gIuYpbKzo5ODc2NTQzMkFA"
    "UNHSw8TFxsfIycq52PgnVqX1ZPS0tOU1tmcXZ8g4t/c2lgWFNSU1deUkQ4LykpLzlFUmFvfo6doZKCc2NURjgsIh8jLTpIVmVwcnV6goqUl4yC"
    "enNua2ttcXd/iJKbpbCqoZiRioWCgYKEiYl6bWBUSUE8Oz9GT1paSzwuIhobIzA+TVxsd2lbT1FKRkZJT1hibnuJlqWzwtHg59nLvrGlmY6EfH"
    "VwbWdaT0U+OzxBSVNfbHqIioWDgoOHjJKYi35zaF9XU1FSV11mbFxNPS0eEQ0XJjVFVWR0dHV5f4aPmaSqnpOIf3dxbGprbXJ5gouWoq67s6OT"
    "hHRkVEQ1JhcNEh8uPU1dbX2MnKWWiHpsX1NJQTw7PkVPWmd1g5GDdmldUkpEQkNIUFpPRT05OT1FT1todoSTop+Pf3BgUEAxIhUPFyQzQlJico"
    "GEiZCXmIyAdWxkXltbXWJpcnyHlKGroJWLgnt2cnFydXqBc2VXST0zLSwwOURRX1JEOC8qKjA6RlRicH9yZVtfWVZWWF5lbnmFkZ6susjX5uDR"
    "w7Wom46CeG5mYV1cXlxTTktMUFZfanaCkJmVk5KTlpufkIJ1aFxRSUNBQ0hQWmZcTDwsHA0GFCQ0RFRkdISFiY6UnKWttKmelYyFgHx6e32Bh4"
    "+Yoq24xLWlloZ3Z1hJOy0iHR8oNUNRYHB/j56gkYJzZFZJPTMsKzA5RFFfbXyLfG1gUkY8NTI0OkRPW1JMSEhMUltmcn6Mmqiejn5vX08/Lx8P"
    "AREhMUFRYXGBkJienY+CdWlfVk9LS01TW2ZxfYqYoZWJf3VtZ2NhYmZsc29fUEEzJx4cIi47SllbT0U9OTo+RlBcaXeFfHFnbmlmZmhsc3uFkJ"
    "uotcLQ3unay7yuoJKEeGxhWFFNTE9UXF1bW19kbHaAjJmmpaOio6aomYp7bV9RRTs0MTM6RE9dXk4/MCIXFBwpOEdWZnWEg4OGipCXoKq0q6Ka"
    "lI+MioqNkJadpa64w8i4qZmKe21eUUQ5MCwuNT9LWGZ1hJOinY19bl9PQTMmHRsiLjtKWWh4hnZnWEo8MCYiJS05RlVgW1hYW2FocnyIlaKvn4"
    "+AcGBQQTIjFxEYJTRDUmJygpGhpZaIemxfU0lAPDs+RU9aZ3WDkZiLf3NoX1hTUVJXXWZsXEw8LR4QDBcmNkVVZVtSTElJTVRcZ3OAjYd9dX14"
    "dnZ3e4GJkZumsr7L2OXk1cW2p5mKfG5hVUtDPjw/Rk9aZ2tuc3qCjJejr7SysrOvpJSFdmZXSTsvJSEkLTlHVWJURjktJiQpMz9NW2p4dHNzdn"
    "uCipOeqbWwqaOem5qanKClq7K7xM/Mva6fkIJ0Z1pPRj88PUNLVWFufIqYp5uLe2tbSzwsHQ8MGCY2RlVldYNzY1NENSYZEhcjMUBQX2toaGtv"
    "dn6Ik5+rsaKSg3NkVUc5LSQhJS87SVdmdYWUpKCRgnNkVkk8MiwrMDhEUV9tfIuRgnVoXFJJQ0FDSFBaZltLOywcDAYVJTVEVGRoYVxZWVxiaX"
    "N9iZaUi4OMiIaFh4uQlp6osr3I1OHu4NHBsqKThHVmWEs/NS4tMDlEUF5te4KIkJmjrbm/tq2moJuSgnJiU0M0JRgRFyMyQVBgXE9EOzU0OD9J"
    "VWJvaWRjY2dsdH2Hk5+subeyrquqqqyvtLnAyNHb0cK0ppiKfXFmXFRPTE1RWGFseISRn6qai3trW0s7KxsMBxYlNUVVZXWBcWJSQjIiEgMOHi"
    "4+Tl5ueHh6foSMlZ+psaeeloh5al1PRDozMTQ7RVFebHuKmZqXjX1uXk9AMiYdGyIuO0pZaHiHinttX1JGOzQxMzpET1xdTj8wIhcVHSo4R1dm"
    "dnBraWlscHeAiZSgoZiRm5iWlZean6Wstb7I0NXb4d7Ovq6fj39wYVFDNSgfHSItO0lYZ3aGlp6mr7m+s6mgmJGMiIFxYVFBMSERAg8fLz5OXm"
    "ZaUUlFREdNVWBqYVpVU1RYXmdxfIiVo7G/wb67urq8v8PIz9be5tfJu62gk4d8cmljXlxdYGZueIKOmqisnIx8bV1OPjAiGBYeKjlIV2d2gnJj"
    "U0M0JRcOFCEwP09fb36Iio6TmqKrsaWbkYiAe3NmWlBIQkFDSVFcaHSCkJCLh4Z7a1tLPCwdDwwYJzZGVWV1hYV2Z1hJOy8mISQtOUdVYlRGOS"
    "4mJSozQE1ca3p/e3l5e3+FjZagq66noKqnpqWnqa6zurm7vcHGzNPbzLysnY19bV1NPi4fEg0XJTVEVGR0g5Ojs7y/s6idk4qCfXl3cmJSQzMk"
    "Fw8VIjFAUF9vZ15YVVRWW2JqXlRLRUNESVBaZnJ/jZyqucjNy8rKzM7S193k7O3f0cO2qp6TiH94cm5sbXB1fISOmaSxrp+PgHFiU0U5LiYlKj"
    "RATlxreoV1ZldIOi0jHiEqN0VTYnKBkZqdoqivtKebj4R6cmxnZWZdVlJRUldeaHJ+i4mBe3h2dmtbSzsrGwwHFiU1RVVldYWCcmNTQzQmGREX"
    "IzJBUFVcT0Q7NjU4QEpWY3F/joqJiYuPlJujrLS7ta+6t7W1trOuq6qpq66yt77Fzsy8rJyMfGxcTDwtHQ0FFCMzQ1Njc4OTo7PDtqmdkYZ8dG"
    "5pZ2dmV0g6LSMfIis4RlRjcnRtZ2RkZmpvYVRIPjYzNDpET1xqeIaVpLTD0tva2tve4ebs6OPf3drNwLSpn5WNhoF9fH1/hIqRmqSvu7KjlIV3"
    "aVtPRDs2NTlAS1dkcoCJemxeUEQ5MS4wN0FNWmh3hpWkrLG2uauekYR4bmRdWFVWWV9iYWJmbHR+iYV7c2xoZmZpXU0+MCIYFh4rOUhXZ3eGgX"
    "FhUUExIRECDx4uPkBGT1pRSkVER01WYWx5h5WamZiVlJSWmp+mrre+wMS6sqqkn5yampueo6mwuMHLva2djX5uXk8/MCIXFBsoN0ZVZXWElKS0"
    "u62gk4Z6cGZfWldXWl1QRDkyLzE4Qk5baXiCfHd0dHV4aVpLPjEoIyUtOUZUY3KBkaCwv8/f6urr7e7m39nU0M3My8vAtaujm5WQjYyMj5OYn6"
    "ixtr24qZuMf3JmWlFKRkVITldhbXqHj4FzZlpPRkA+P0VNWGNwfoyaqbjAwbOkloh6bmJXT0hFRkpRWmVydXuCi4V5bmVeWFZWWV9TRTguJyUr"
    "NEFOXGt6ioJyYlJDMyQXDxQiMC4xOURQXllVVFdcY2x3g4+clI6JhYSEh4uRmKCqtLW3raSclZCMioqLj5Saoqu1wL+woJCBcmNURjktJSMoMj"
    "5MWml4iJentrWmmIp8cGRZUUpHR0tSWk9HQT5ARk5YZHF/eHJvbnBzdGRVRTYoGxMXIzFAT19ufo6erb3N3e368+ng2NDKxcC9vLu8v8K5saqk"
    "oJ2cnJqYmJqdoqivuLCilYh8cWdfWVVVV1xkbXiEkJeKfXFmXFVQTk9TWmNueoaUorC+zLytno+AcmRXS0E5NTY7RE9baXeFkIl7bmNYT0lGRk"
    "pRW09EOzY1OUFLV2RygI+EdWZXSDotIx4iKiEeIy06SFdmZWRma3F5g46Zj4Z/eXZ0dHd8goqUnqmrrKGXjoeBfHp6e3+FjJWeqbXBs6SVhnhq"
    "XE9EOzUzNz5IVGJvfo2bq7qvoJGCdGZZTUM7Nzc8RE9bVVBOUFRbZG97cWljX15gZGpjU0MzIxMEDR0tPU1dbX2MnKy8zNzs8ufd08rCu7Wxrq"
    "yrrK+zuL+1q6Kak46KiIiKjpOZoau1q5+Th311bWhlZWdrcnqEjpqgk4d8cmpkX15fYmhweoWQnaq3xb+5qZmKe2xdT0E1KyYnLjhFU2JxgI+B"
    "c2VYTEI6Njc8RE9aUUpGRUhOV2FteoeViXpsXVBEOTIuMCEUDhclNENTY3J0dnp/h4+ZjYN5cWpmZGVobXR9h5Ofo6GVi4F4cm1qamxwd3+Ik5"
    "6qt7Clm41/cmZaUElEQ0ZMVF9reIWTobC6q5uMfW5fUUM3LScoLjhFUmFgXl9jaXF7b2RbVFBOUFVcY1RENCUXDRIgLz5OXm19jZ2tvc3d7Ofc"
    "0ca9tK2moZ6cm52fpKmwqp+VjIV/enh4en6EjJSeqbWpnpSKg3x4dXV2eoCHkJqlqp6TiYB4c29ub3J3foaQm6ezwLixqqWWh3dnWEg5Kx4WGC"
    "IvPk1dbHyLe2xeT0I2LCYnLjhFU19ZVVVXXGRteISQnY+Bc2ZaT0dBPi4eDgMSIjJCUmJygoaJjpWcj4N3bGNbVlRVWF9ncXyIlZuXi390a2Nd"
    "WlpcYWlyfIeUoa6kmY+Gf3lxZ15YVFNVWmJrdYGOm6m3uKiYiHlpWko7LSAYGSIvPUxca25vcnh/cWRYTkZAPkFHT1pYSTotIx0gKTVDUmFwgI"
    "+fr77O3und0cW6sKefmJKOjIuNkJWbo5+TiH92cGtoaGtvdn6Ik56qo5mPhn95dXR0d3yCipOeqbSpn5aOh4J/fn6BhoyUnaeyvbSropuWkoV1"
    "ZVVFNSYWCAwbKztKWmp6h3hoWEk6LB8XGCIvPk1caGVlZ2tyeoSOmqWXiX1xZlxVUEAxIxcSGSY1RFRjc4OTmJ2jlIZ5bGBWTUdERUlRWmZyf4"
    "2VjoF0aF5VTkpKTVNbZXF+i5ilmY2DeXFqZmRlZ2RjZWlveIGMmKSxvramlod3Z1dHNycYCgsaKTlJWWl5f4KGeGlbTkI4MS8yOURQXVBEOTEt"
    "LzU/TFlndYSTo7LC0eHg08a6r6SakYmDf3x8fYGGjZWViH1yaWFbWVhbYWhxfIiUoZmNgnlwamZkZGdtdH2Hk5+rtayjnJaSj46OkZWaoqqzuL"
    "OonpWNh4J/dWZWRjYnGAwPHSw7S1tre4Z2ZlZGNiYXCAwbKjpKWmp1dXd6gIeQmqWqoJOHfHNqZFVGOS0lIiYwPEpYZ3eGlaWsnY5/cWNWSj84"
    "NDU7RE9caXeGkId4a15SRz87Oj5FT1tndYORnI+Dd2xjXFZUVVhfZ3F4foWOmKOuurSrpJeHd2dXRzcoGQsNGyo6SVlpeYmRgnJjVEY4KyIfIy"
    "06SFdaT0ZAPT5DTFZib3yLmai3xtXk2Mq9sKSYjYN7dG9sbG1xd3+IjH9yZlxTTElJTFJbZXF+i5mPgnZsYltWVFVYXmdxfIiVo7C5sauloZ+e"
    "np6cm5yfpKmonJGHf3hzb25oWUo7LiIbHSUyQE9ebX2GdmZWRjcnGAwOHCs7SlpqeoWGio+VnaeqnpOKgXp0cWpcT0Q6NDI1PEZTYG58i5qpqJ"
    "iJeWpbTT8zKSQmLTlGVGJxgI2BcmNVRzsxKyovOERRX259jJSGeWxgVk1HREVJUVpmcn+Nm6SuubGnnpaPiXlqWks8LiIaGyMwPk1cbHuLj39v"
    "X1BAMSIVDxckM0NSYlxUT01OUllibHiFkqCuvcva39DCtKeajYJ3bWZgXFxeYmlyfIV2aVxQRT05OT1FT1todYSShnlsYFVNR0RFSVFaZnJ/jZ"
    "upuMC5sKael5KOjIuNkJWbnpGGe3FpY2BeYF9RRDgvKywyPEhWZHKBiHhpWUo8LiIbHCUxP05dbXyMlpmepKutoJOIfXNrZWFgYVpQSENCREpT"
    "XWl2g5GgrqWVhXZmVkc4KR0VFyIwP05ebX2LfG1dTj8xJRwbIi48SllpeIiOf3FjVkpAODQ1O0RPXGl3hpWks7GlmpCIgHp3bmBSRDgvKSowOk"
    "ZUYnB/j45+bl5OPi8fDwIRITFBUWFqY19dXmFnb3iDj5uotsTS4NnKu62fkYN3a2BXUU1MTlRcZnF9cGFTRTkvKSkvOERSYG9+jX9wYlVJPzg0"
    "NTtET1xpd4aVpLO6rqOZkYmDfnx7fYCGjZWHe29kW1RQT1BVWk9FPjs7QEhTXmt5h4x9bl9RRDgvKisxO0dVY3KBkJ+prbKzpZeKfXFnXVZSUF"
    "JWXVdTUlRYYGl0f4yZp7SklIR0ZFRENCQVBgwcLDxMW2t7inpqWko7KxwODBgnN0ZWZnaGiXlqXE1AMyokJi05RlRicYCQn6+nmo+EenJrZ2Vl"
    "W09FPTk6PkZQXGl3hZSPf3BgUEEyIxcRGCU0Q1NicnJubW1wdXyFj5qlsr7M2ePUxbWmmIl7bWBUSkI9PD9GT1pndGtbTD0vIhoaIi48S1tqeo"
    "h5altNPzMpJCYtOUZUYnGBkJ+vsKOYjYN7dG9sa21xd3+If3FkWE5GQD9BR09aU01KS09WXml1go+Rg3VnW09FPjo7P0dSXmt4h5Wks7y7rJ2P"
    "gXNnW1BIQkBCR1BaY2JjZ252f4qWoq+0pJSEdGVVRTUmFwwQHi09TFxsfIp6alpKOiobDAgXJjZGVmZ2hoV2ZlZHOCodFRciMD9OXm19jZyrnp"
    "CEeG1kXVdVVllbUkxJSU1UXGdzf42bkoJzZFVHOS0kISUvO0lYZnaBfn19gISLkpulsLzI1eLf0MCxoZKDdGZXSj40LSwwOURRXm1oWUk5KRoM"
    "CxkoOEhYZ3eFdWZWRzgpHBQXIjA/Tl5tfY2drKaZjYF2bWVfXFteYmlyfHhpW05CODEvMjlEUF1dWlteZGt1gIuYmIt+cWVbU01KSk5VXmh0gY"
    "6cqrnGtqeYiXprXVBEOjMwMzpEUF1rc3d8g4yWoayvpp6Wh3doWEk7LSIcHic0QlBfb36Le2xcTT4vIhgXHyw6SVhoeIeEdGRURDQkFQYMHCw8"
    "S1tre4ubpJaIem1iV05IRUZKUVpcWVlcYmlzfYmWo5aHeWpcT0Q6MzE0O0VSX217io6MjY+TmaCosrzH0t7r3c29rp6Of29gUUI0Jx4cIi07SV"
    "hnaFhJOSkaCwsZKDhIWGd3hHRkVEQ0JBQGDRwsPExcbHyLm6uekYN2a2BXUExMTlRcZnFzY1RGOCsiHyMtOkhXZmprbXJ5gouWoqGUh3xyaWFc"
    "WlpdY2t0f4uXpLLAwrOjk4R0ZVZIOi4kICQtOUdWZXSDi5GZoqyuo5mQiYJ8bV9RRDkwLC00PkpXZXSDj39wYVNFOC4nJiw2Qk9ebHuLhHRlVU"
    "U1JhcMEB4tPUxcbHyMm56PgHJkV0tBOTU2O0RPW2lpbHB3f4mUoKucjoBzZlpQSENBQ0lSXGh1gpCenJ2fo6iutr7I0tve49vMvKycjHxsXE09"
    "LR4RDRcmNUVVZGtbTD0vIhkZIS48S1pqeYR0ZFVFNSYXDREeLT1NXGx8jJyml4l7bWBUSkI9PD9GT1pnb2BQQDEiFQ8XJDNDUmJye32Bh4+Yoq"
    "2qnpOIf3dwbGpqbXJ4gYuVoa26yMCwoZGBcWFSQjMkFxAXIzJBUWFwgJCgp6+vo5eNg3p0b2xnWk9GPzw9QkpUYG17iZSFd2lbT0Q8NzY6QkxY"
    "ZXOBkId3aFhJOy0iHB4nM0FQX29+jp2ZinprXU5BNCslJy44RVNicXt/hY2WoKuypJaJfHFmXVdSUVNYX2hzfouYpqytr7K3vcTHx8nLz9Tay7"
    "urm4t8bFxMPCwcDQYUJDREVGRvYVJFOC4oKC44RFFgbn2Gd2dYSTstIhweJzRCUWBvf46eoZKDdGVXSj40LSwwOURRX21eTz8vHw8CESExQVFh"
    "cYGNkJadpa64tamelYyFf3t6enyBh46Xoay3xNDAsKCQgHBgUEAwIBABECAvP09fb3+Pn6+0ppmNgXZtZV9cW11cVE5MTFBXYGt2g5CajH9yZV"
    "tRSkZGSU9YY257iZeLfG1fUUQ5MCwtMz1KV2V0g5KUkYZ3Z1dIOSseFhgiMD5NXWx8iY2SmaGqtayfk4d9c2xmYmFiZm11fomVoa68vb7Cv7u5"
    "t7e5u8DFy8y8rJ2NfW1eTj8wIhcUHCk4R1ZmdWhbT0Q8ODg8RE5aZ3WDi3xtXlFEOTAsLTQ+SldmdIOSm5iOfm9fUEI0Jx4cIi07SVhgYFBBMi"
    "MXERglNENTYnKCkqClq7K7xcC1q6KalI+LioqMkJWcpK23vsXOwLCgkYFxYVJCMyQXEBYjMkFRYXCAkKCwrJ6Qg3ZqYFdQTEtOVFxeW1xfZW12"
    "gY2ZopWIfHFnX1lWVlheZW55hZGfkYJ0Z1pPRj88PUFKVGBte4mKhYKBdWVVRTUlFgcMGys7S1tqd3p+hIuUnqm1qZ6TiYF6dXJxcnZ7gouVoK"
    "u4xMW9trCsqaenqaywtr3Fu6+fkIFxYlRGOS0mJCkzP01banlxZVtSS0hIS1FaZXF9i5CCdGdaT0Y/PD1CSlRgbXuJkYyIhnxsXEw9LR4RDBcm"
    "NUVMUltVRzktJCElLztJV2Z2hZSktLnAyNHLwbiwqaOem5qam5mZmp6iqK+4wcKyo5OEdGVWRzotIyAjLTlHVWR0g5KiqaaXiXptYFRJQTw7P0"
    "ZPWmdsb3R7g42Yo6uek4d+dW5pZmZobHN7hZCbppiKfXFmXFROS0xQV2BrdoOCe3VycXJlVkY2JxgMDx0sPEtbZ2dqb3V+iJOeq7SqoJePiYSC"
    "gYKFipCXoKq0wMG3r6ehnJmYmJmcoaevt6+lnJSGd2lcT0Q7NTQ4P0lVYnB/fHFoYFtYWFpgZ3F7h5SYin1xZlxUTkxNUVdga3eDioJ8eHZ3a1"
    "tMPCwcDAYVJDQ4PUVPW09EOjMxNDtFUV9te4qZqLfHysjGxsjFvreto5uUj4uJiYuOk5qiq7XAtqeXiHprXVBEOTIvMjlDT1xqeYiXnJmXkoJ0"
    "ZVdJPTMtLDA5RFFfbXyDiZCZo66nnJKKgnx4dnZ2eHuBiZGbpq6glId8cmliXltcX2VtdoF+dGxmYmFiZVlKOy4iGx0mMkBPWlhYW2BocXyIlK"
    "GtoZeNhH13dHJzdnuBipOeqbW1qqGZko2JiIiJjZKZoaujmI+Gf3lyZlpRSUVER01VYGx5hoh+dW9qZ2dqbnV9h5KeoJOHfHJpYl5cXGBmbXeC"
    "hnx0bWlmZ2leTj8wIhcVHSkoKS44RVJaUEhDQUNJUVxodYKQn628vrq4tra4u7eroJaNhoB8eXl7f4WMlZ6ptbusnY+Bc2ZaUEdBP0FHT1pmco"
    "COko2Jh4d+b19QQTMnHhwiLjtKWGh3h5aeprCznJGGfHRtaWdnaW51foiTnqu3qp6TiH93cW1rbG90e4N+cmheV1JRUlZdUUQ4MCssMjxIUUtI"
    "SEtSW2VxfoyZo5eLgHZuaGRiY2ZsdH2Hk5+sqZ6Ui4R+enh4en6Ei5SemI2CeHBqZmRkXlhVVFZbYmx2go+Ui4R+end3eX2Di5SeqKqek4h/d3"
    "FtbGxvdHuDhnpvZl9ZV1daYFRGOS0mJCkiGRkiLz1MW11XUlFTV19ocn6LmKa0ta+rqKanqKutoJSKgHhxbGlpa3B2foiTnqq3sqSWiX1xZl1W"
    "UU9RVVxmcHyJi4R+end4emxcTDwtHhAMFyY2RVVldYSUpLS2qZKGem9mX1lXV1pgaHF8iJWir7Spn5WNhoB9e3x+g4mCdGhcUUlDQUJIUFpPRT"
    "47PEBITkQ8ODg8RE9baHaEk5qNgHRqYFlUUlNXXmdxfImWo56SiH52b2poaGpvdn6Ik4+CdmxiW1ZUVFheZGRmanB5go2ZoZmSjYmHh4mNkpmh"
    "qrSuo5mRiYN+fHt8f4OJinxvZFlQSkdHS1JbT0Q7NTQoGQsLGSk4SFhoZmJhYmZtdX6JlaGurqagm5iXl5icoZaKfnNqYl1aWVxhaHF8iJShrr"
    "qsn5OHfHNrZWFfYWRqcnyHh351b2poaGprW0s7LBwMBhUlNERUZHSElKS0raCKfG9kWVBKR0dLUltlcX6Mmqi3taujm5WQjYuMjpKKe2xeUUU7"
    "NDEzOkRPW1NNS0tPUUQ4LigoLjhFUmFvfo6ShHZqXlNLRUJESFBaZnKAjZyUiHxxaGBbWFhbYGhxfIiGeGxgVU1HREVJUVpmcnl/ho+Zo6+noZ"
    "yZl5eZnKGnrrewo5iNg3t0b2xrbXF3f4J0ZllNQzs3NzxET1pRSUU4KRkLCxkpOUhYaHVycXJ2e4KLlZ+rqaCYkYyIh4eJjZKNgHNnXVRNSklN"
    "U1tlcX6Lmae1tqmek4mAeXRwb3B0eYCJh3xxaGBbWFhbYF1OPzAiFxUdKjhHV2Z2hpWltKaYgnRmWU1DOzc3PERPW2h2hZOiscC4sKmkn5ybm5"
    "mUhXVmV0k7LyUhJC05R1ViXVtbWks8LiEZGSIvPUxba3qKi31uYFNHPTYyNDpET1xqeIeWi35xZVtSS0hITFJbZXF+f3BiVUk/NzQ1O0RPXGl3"
    "hpScpa+6trCsqaenqauqqamqp5mNgXdtZV9cW15iaXJ8bV9QQzYtJyguOEVTX1hMPS4iGRkiLz1MW2p6goGChYqQmKGrqJ2TioN9eXd3eX2Dhn"
    "hqXVFHPzo6PUVPW2d1g5KhsLSonpSLg315d3d6foSLi35xZVpSS0hIS1JbVEY5LiYlKjNATVxqeomYqK+gkXxtX1BDNy0nKC44RVNhcH+Ona29"
    "xr+0qqGZko2Jh4JyYlJDNCUYERcjMkFQYGxqZ1hIOCgZCwsZKTlJWGh4iId3aFlLPTEnIyUtOUZUY3KCkYR2aFtPRD04OD1FT1todnlqW00/My"
    "kkJi05RlRicYGQoK+7xsW/u7iwqaOempmZmp2Rg3drYFdQTExOVFxmcWlZSjstIBgYIi89TFxgUkU4LykpLzlFUmBvfo2RkpSZn6auqZ2Rhn10"
    "bmlnZ2pudX5xYlRHOjAqKi84RFJgbn2MnKuqnpKHfXVuamdnam91foR1aFpORDw4OD1ET1tPRDs2NDhASlZjcX+Onayqm4x4aVlKOy0gGBgiLz"
    "1MXGt7i5qqusC0qJ6Ui4N9eXd3cWFRQTEhEQEPHy8/T19vd2dYSDgoGQsMGik5SVloeIiDdGRURTYnGhMXIzFAT19vfo1+b2BSRDguKSkuOEVS"
    "YG91ZlZHNykcFBciMD9OXm19jZ2tvMzNwbaso5uUjouJiYqOiXttYFRKQj08P0ZPWmdmV0c3JxgJCxoqOUlZaFtPRT04OT1FT1todoSToaGkqK"
    "2sraCThntwZ19aV1daYGhxbF1NPzAkGxoiLjxLWml5iJiooZSHe3FnYFpYWFtgaHF8b2BSRDguKCguOEVSWlFKRURHTVZgbHmHlaOxqJiIdmdX"
    "RzcnGAkLGio5SVlpeYmZqbm3qp6Sh311bmpnZ2piUkIzJBcPFSIxQFBgcHpqW0s8LiIZGiIvPUxba3qKgnJiUkIyIxMEDh0tPU1dbX2JempbSz"
    "0uIhkZIi49TFtqdGRURDQkFAYNHCw8TFxsfIybq7vLwraqoJaNhX97eXl7f4N0ZVdKPjQtLDA5RFFfZ1dHNygYCw0bKjpKWWllW1JMSEhMUltm"
    "cX6Mmaioo5+dnJ2Yin1wZFlRSkdHS1JbZWlaSjoqGw0LGCg3R1dndoaWppmLfXFlWlFLSEhLUltlcWpbSzwuIRkZIi89TFtfWFVUV1xjbHeDj5"
    "yqtqaWhndnV0c3KBgLDRsqOkpZaXmJmam0rqGUh3txZ2BaWFhbYFZIOi0jHyIsOEZUY3N+b2BSRDgvKSkvOUVTYXB/joNzY1NENCUXDhMgLz9O"
    "Xm5+iHhoWEg4KRkLCxkpOEhYaHRkVEU1JhcNER4tPU1cbHyMnKy8xrmsoJSJf3dwbGlpa3B2b19QQjQnHhwiLTtJWGhaSzwuIhobJDA+TV1scW"
    "hgW1hYW2BocXyIlKKgmZOPjYyOkYN0Z1lNQzs3NzxET1toWUk6KhoLCRcnN0dWZnaGlqGSg3VnWk5EPDg4PERPW2hoWEg4KBkLCxkpOUhYaGhl"
    "ZGZqcXmDjpmms7amlod5aVpLPC4iGhskMD5NXGx7i5ulpKSZi31xZVpRS0hIS1JbUEQ5Mi8xOEJOW2p4hHVoW09FPTk5PUVQW2l2hZOFdmZXSD"
    "otIx0gKTZEU2JxfHp4aFhIOCkZCwsZKThIWGh3Z1hJOy0iHB4oNEJRYG9/jp6uvb6wo5aJfXNpYlxZWVxhaGxcTD0tHhEMFyY1RVVlYFJEOC8q"
    "KjA6RlRicX52b2poaGpvdn6Ik56bkoqEgH18foF9bl9RQzctJyguOEVSYVxNPS8iGBcgLTtKWWl4iJicjX1uYFFEOC4oKC44RVJhaFhIOCgZCw"
    "waKTlIWGhsbnJ2en+Hj5mksLy4qJiJfW5gUkQ4LyoqMDpGVGJxgI+YlZSUkoN1Z1pORDw4ODxET1pPR0E/QEZOWWVxf4t+cWVbUkxJSUxTW2Zy"
    "f4yZintsXlBEOTEtLzZATFlocWxqampbTD0uIhkZIi89TFtqem1eUUQ5MCwtND5KWGZ0g5KiscC3qZuNf3NnXFNNSUlMUltlW0w8LBwMBhUkNE"
    "RUZGhbT0U9OTo+RlFdaneGhH56eHh6foSMlJ6Zj4V8dXBtbG5yeGlaSjstIBgZIi89TFxhU0U4LignLTZDUF5tfIubmYl5alpLPC4hGRkiLz1M"
    "W2pbSz0uIhkaIi89TFtdXF5jaXJ8h5OgrrvGu6ucjIN1aFtPRT05Oj5GUV1qd4aOiYaEhYd9bmBRRDguKCguOEVSXVVQT1BUW2Vve4iUiHxxaG"
    "FbWFlbYWlyfYiVnpCBdGdaT0ZAPT9ETFdiamNdWlpcYFJFOC4pKS84RVJgb350Z1pPRj88PUJKVWFte4mYp7bBsqOUhXdpXFBGPjo5PUVPW15O"
    "PzAiFxUdKThHVmZxZVtTTElKTVRdZ3OAjZONioiIio2TmaKbj4N4b2dhXV1eY2pnV0c3JxgKCxopOUlZaFtPRDw3NztDTVlmdIKRoJeHd2dYSD"
    "goGQsLGSk5SVhoYFJEOC8pKS85RVJRTUxOVFxmcX2KmKa0w7+woZKLfnFlW1NMSUpNVF1nc4CHf3p2dHV3eWpaSzwuIRkZIi89TFtkYF9gY2px"
    "e4aRnpOIfnZva2hoa3B2f4iTn6WXin1xZlxUT01OU1liaF1UTkpKTVNbT0U9ODg9RU9baHaEfXFmXFROTE1RWGFrd4SRn627va2ejn9wYlNGOj"
    "AqKS84RFJgVEY5LSYkKTM/TVtqeXFoYVxZWV1ianN+ipahnZmYmJmdoqigkoV4bGJZUk5NT1RcZldHNygZCw0aKjlJWWllW1JLR0dKUFljb3yJ"
    "l6aXh3dnWEg4KBkLDBopOUlZaGhbT0U9OTk9RU9KQj08P0ZPWmd0gpCfrr3EtaeZlIh8cWhhXFlZXGJqc36DeXFrZmRlaG1nWEg4KBkLCxopOU"
    "lYaHBvcHN4f4iRnKielIyEfnp4eHp/hYyVn6qtoJOHfHJqY19dXmJoal1RRz86Oj5FT1tSTEhITFJbZnF+jId8cmliXlxcYGZtd4KNmqe0wrqq"
    "mot7bFxNPjAjGxoiLjxLWlxPRDs1NDg/SlZjcXt2cnBraWlscXeAipSgrKypqKiprK2omYp8b2JWS0M+PUBGT1paSzwuIhoaIzA+TVxscWdgWl"
    "dWWV5mb3qGkp+pmYl6altLPC4iGRoiLz1MW2txZVtSTEhITFJKPjQuLDA5RFFebXuKmqm4yLyuoZ6TiH52cGtpaWxxd4CDd2xjXFdUVVlfZ1hI"
    "OCgZCwwaKTlJWWh4fn+Ch42Vnqizq6GZk46KiIiKjpOaoquztqqek4mAeHJvbW5xcWNURzsxKyovOERRX1tYWFtgaHF8iJSTiH93cW1sbG90e4"
    "SNmKSwvci5qZmJeWlZSToqGw0LGSg3R1dmWlFJRURHTVZgbHVtZmJhYmZrc32GjZagq7e8ubOspaCdm5OEdWdZSz81Ly0xOURQXlJEOC8pKjA6"
    "RlNicH51bmlnZmltdHyGkZyprJyNfm9gUkQ4LykpLzlFU2FwfHFoYFtYWFtRQjQoHxwiLTtJWGd3hpamtcXEt6qpnpWMhX97eXl7gIaHeWxhVk"
    "1HREVKUVpbSzwuIhoaIi89TFtreoqPkpaco6u0vrivqKKdmpiUkZCRlJidpK20qZ+WjYeCfn1+fGxdTj8xJBsaIi48SlppaGhqb3Z+iJOen5WN"
    "hoF9fHx/g4mRmqSvusfIuKmZiXlpWUk5KRoLChgnN0dXZ2dfWFVUVltjbHJoX1dTUVJXXWZxfImWpLLAua+mnZeRjYuLgHBhUkM1KR8dIi06SV"
    "hbT0U9OTk+RlBcaXeFg315dnZ4fIKJkpyns7ChkoR1aFtPRT05OT1FUFxpdoV+dm9raGhdTT0uHxENFyY1RVRkdISUpLTDzcG1tauimpOOi4mJ"
    "i4+Of3FjVkpAODU2O0RPXFJEOC8pKS85RVNhcH+OnaGlqrG4wcvBtaugl5CJhIGAgYSJj5egqbSso5yWkY6NinpqWko6KxsODBgnN0dWZnZ4en"
    "6EjJSeqaujm5WQjYyMjpKYn6ewusXPyrqqmop7a1xMPS8iGRggLTtKWml0bWhlZGZqcXVoXFFJQ0FDSFBaZnOAjpyrua2jmZCIgn57e3xtXU4+"
    "Lx8SDRclNURUZFtSTElJTVNcZ3N/jZKMiIaGiIuRl5+ps762p5mLfnFlW1JMSUlMU1xmcn+Mi4R+enhsXEw8LBwNBRQkNERUZHODk6Ozw9PLwM"
    "G4r6iinZqZmZuYiXprXE1ANColJi45RlRbT0U9OTk9RVBcaXaFk6KxtLm/xsjEt6uflIqCenVycHF1eoGJk56ptrGqpaGemYl5alpKOioaDAkX"
    "JzZGVmZ2hoqNk5mhq7W5saqkoJ2bnJ6ip62xs7a7wci8rZ2Of3BhUkU4LignLTdDUV9taWZnaW51eXttX1FFOzQxMzpET11qeYeWpq+jl4yCen"
    "Nua2ttbF1NPS0dDQQTIzNDU2NoYVxZWVxiaXN9iZahnJiWlpiboKattb/Dva+hlIh8cWhhW1hZW2Fpcn2IlZmTjYp9bl5OPzAiFxQcKTdGVmV1"
    "hZWktMTU1svOxb23r6ael5KOi4Z2ZldHOCodFRciMD9OXVtSTElJTFNcZnJ/jJqot8TAvLq4uK2glIh+dGxmYmBiZWtzfYeTn6y6ubSwq5uLe2"
    "xcTT4vIhgXHyw6SVloeIeXnaGor7jBxr+4s6+tq6yno6GgoaOnrLK6wLGik4R2aFtPRDw3NztDTVlmXllXV1pgZ3F2ZldJOy8lISQtOUdVZHOD"
    "kqKmmYyAdmxkX1tbXWJeT0AxIhcTGyg2RlVldHBraWlscHd/iZSgrKuopqanqq+tra6wtLm3qp6TiH52b2toaGtwdn+Ik5+oop2QgXJjVEY5LS"
    "YkKTI/TFtqeYiYp7fG1uLX08a6rqOZkImCfnx7dGRURDUlFQYMHCw7S1toYVtYWVthaXJ9iJWisL63sa2qqKill4p+cmdeV1JQUlZdZnF8iZak"
    "ssDDva2ejn9wYVNFOC4nJyw2QlBebXyLmqqxtr3FztTNx8G2raWemJSRkJGTmJ2krba3qJqMfnFlW1JLR0dKUVljWVBKR0dLUltlcWJTQzQlGB"
    "EXIzJBUGBwf4+fnZCCdmpfVlBMS05TXFRGOS0lIygxPktaaXh/e3l5e3+FjZagqra6uLavqKOfnZ2eoaWqsaeckomCfHh2dnh6f4WMlZ+qsaee"
    "lYZ3aVxPRDs1NDc/SVVicH6NnKu6ytnd28q8r6OXjYN6dG9sa21lVUU2JhcMEB4tPExcbG9raGhrcHZ/iJOfq7iwqKKdmpiYmpCCdGdbUUhDQU"
    "JIUFpmc4COnau6ycGyopSFdmhbT0Q8NzY6QkxYZXOCkJ+uvcXL09vazcG1qqCXj4mEgYCBhIiPl5+ptK+ilIh8cWhgWldXWl9mWU1DOzc3PERP"
    "W2hhUUExIRECDx8vP05ebn6OnpeIemxfU0lBPDs+RU9aT0Q6NTM2PkhUYW99jIqJiYuOlJujrLbBvLKpoZqUkI2NjpGWnKOckIV8c21oZmZpbn"
    "V+iJOeq6abkYiBe3JmWlFJRURGTFVga3iGlKKxv87Rzsu6tKaZjYF2bWVfXFtdYllKOy4iHB4nM0FQX25+enh4en+FjJWfqrWropqTjoqIiIqJ"
    "emxeUUU7MzEzOkRQXWt5iJemtcXGt6iajH5yZVtRSkdGSVBYY297iZeltMLR2uHe0cO2qp+UioF6dXFwcXR6gYmTnqm2q56TiH51bmpnZ2ltXl"
    "BDNi0nKC44RVNhYlJDMyQXDxUiMUBQYG9/j5+RgnNkVkk9MywrMDlEUVpQSURDRktUX2p3hZOamZmanqOpsLnCvLGmnJOLhYB+fX6Ch42WkoV6"
    "b2ZeWVZXWl9ncXyIlaKbj4V7c2xoZWZeWFRUVltia3aCjpypt8bIwr67qqqekIN2amBXUExLTlRcUUQ5MCwtMz1JV2VzgoqIiIqOk5qiq7Wqn5"
    "WMhX97eHh6fnVmV0g7LiUhJC05R1Vkc4OSorLBwLWqoJWIfHFnX1pWVlleZW95hZKfrLrJ1+bl18i7raCUiH10bGViYGFla3N9h5OfrLWpnpSL"
    "g315d3d4aVlKOy0gFxgiLz1MXGZXSDotIx8iKzhGVGNzgpKdjX5uX1BBMyYdGyIuO0pZXlhUU1VaYWp1gY2bqKmpqq2yt77Gv7Kmmo+FfXZxbm"
    "1vcniAiYl8b2NZUElGR0tRW2VyfoyakYV5bmVdWFZWWV9kZGVqcHiCjZilsr/AubOvq5qal4l6bWBUSUE8Oz9GT1pPRj87PEFJVGBteoiXmJia"
    "naKosLirn5OJf3Zwa2loa29yYlJDMyUYERcjMkFRYHCAkJ+vv7aqnpOJgXp0cW5pZmZobXN7hZCcqLXC0N7s39DBs6WXin1xZ15XUlBSVl1mcX"
    "yJlqSuopeNhH14dHNzdmZXRzcnFwkLGio6SVlpXVBEOTIvMThCTltpeIeWm4t7a1tMPCwdEAwYJjZGVWVnZGNlaW93gYyXpLG4ubq9wLy5uLap"
    "nI+EeW9nYl5dX2NqcnyCc2ZZTUI6Njc8RE9baHaFk4h7bmJYT0lGRkpRW2VyeX6Gjpijr7u6sqqkn5yKiouCdGVXST0zLSwwOURRXFROS0xQV2"
    "BqdoOQnqioqq2xt76wopWJfXJpYVxZWVthaGBQQTEhEQEPHy8/T19vf4+fr7qtoJOIfXNrZWFgYWVrc3yCiZKcprK+y9jm6dnKu6yej4F0Z1tQ"
    "SEJAQkhQWmZzgI6do5eLgXdvaWRjY2dnV0c3KBgLDRsqOkpaaWZaT0dBP0BGTlhkcX+Nm5uLe2tbSzsrGwwHFSU1RVVldXNzdHh9hY2Xoq66x8"
    "W9trCsqaiooZOFeW1iWVJOTU9UXGZxfG1eUEI2LCcnLjhFU2Fwf46Bc2VYTEE6NjY8RE9baXeFlJylr7q4raSclZCMenp8fm9fUEEzJx4cIi47"
    "SlhiXVtcX2VtdoGNmaa0uLm8wMW3qJqMf3JmXFNMSUlMUltiUkIzJBcPFSMxQVBgcICPn6+zpJeJfXFmXVZSUFFWXWZxfImWpLK9ydXh7uXVxr"
    "anmIl6bF5QRDozMDM6RFBda3mIl5qNgXVqYVpVU1RYXlpLPC4iGhskMD9NXWxxZl1VUE5QVFtkb3uHlaKcjHxtXU4+MCIYFR0qOUhXZ3aDg4SH"
    "jJObpK65xMG4r6ihnZmYmJmLfW9iVkxEPz1ARk9aZ3RoWUk6LB8XGCIvPk1cbHuKe2xdT0E1KyYnLjhFU2Fwf4+erre4rKGXjoeBfGpqbHBsXE"
    "w8LR4QDBcmNkVVXGFobG5zeoONl6OvvMjJzM/AsaKThXZpXFBFPjk5PUVPW1ZIOi0jHyMsOEZVZHOCkqKxrJ2PgXNmW1BIQkBCR1BaZnOAjp2s"
    "usnT2eDi0sOzo5SEdWVXSDouJCAkLTlHVmR0g5OShHdqXlRLRUNESVBaUkQ4LyoqMDpGVGJxd3NqZGBeYGNpcXuGkZ6rn4+AcWJTRTkuJiUqNE"
    "BOXGt6iZOUl5uhqLG6xMC1q6GZk42KiIiKhXZnWUxANi8tMTlEUF5sZlZGNicXCQwaKjpKWml5hndoWEk6Kx8WGCIvPk1cbHyLm6SoraGVi4F4"
    "cm1aWlxhaVtLOywcDAYVJTRESk1TW2VxfoiQmaOuucbS2dvMvK2djn9wYVNFOS8pKS84RFJdUEQ5Mi8xOEJPXGp4h5altaeYiHprXVBEOjMwMz"
    "pEUF1reYiXpra/xMvS2tDAsaGRgXFiUkIzJBcQFyMyQVFhcICQjH1vYVRIPjYzNDpET1tPRT06Oj9GUV1qbmhkYmNmbG9zeH+HkZyosqOUhXdp"
    "XE9EOzY1OUBLV2RxgI6dpKaqsLa+x8G1qZ6Ui4R+enh4en5xYlJENikgHSMtOklXZ2ZXRzcnGAwOGys6SlpqdnZ1ZVZGNiYWCAwbKjpKWmp6ip"
    "KUmJ6Xi390a2NdSkpNU1tdTj8wIhcVHSo4Ojo+RU9bZ3WDkqCvucTQ3OnZybqqmop7a1xMPi8jGhoiLjxLWlpQR0E/QUZPWWVyf42cq7Kjk4R0"
    "ZVZIOi0kICQtOUdWZXSDk6KrsLW8xM3QwLCgkIBwYFBAMCAQAQ8fLz9PX29/j4d4aVpLPjEoIyUtOUZUW1NMSUpNVF1naWBZVFJTV15mcXyJlZ"
    "6os7ipm41/cmZaUUpGRUhOV2FteoeVo7K2ur/FzMW4q56TiH52b2poaGpvbl5OPy8gEw4XJTREU2NpWks8LiIaGyQxP05daGZmaWZWRjYnGAwO"
    "HCs7S1tqeoGChYmPjoF0aF5VTjs6PkVPW1RGOS4mJSozMSsqLzhEUV9ufYybq7rK2efo2Mi4qJiIeGlZSTkpGgwLGSg4SFdmXVVRT1BVXGVwe4"
    "iVo7GwoJGBcWFSQjMkFxAXJDJCUWFwgJCYnKGnrrfBy8CxoZGBcWFSQjMkFw8WIzJBUWBwgJCEdGRVRTYoGxMXIzFAT19hXFlaXWJqaV1TSkRC"
    "Q0hQWmZygI6cqrm+sKKViHxxZ19ZVVVXXGRteIOQnau5xcnO08u9r6GUiHxxaGBbWFhbYGhdTT0tHQ4EEyMyQlJibl9RRDgvKisxO0dUXllWVl"
    "pfWUo8LiIbHCUyQE5ebXNxcnV6gYd4a15SRz8rKi84RFFcT0Q7NjQ4MSQbGiIuPEtaaXmImKi3x9fn6NjIuKiYiHhoWUk5KRoLChgoOEdXZ2tk"
    "YF9gZGpye4aSnqu5sKCQgHBgUEAwIBAAECAwP09fb3+GiIySmaGqtcDCs6OThHRlVkg6LSMfIyw5R1Vkc4OSgnNjU0MzIxMEDR0tPU1dbWtpaW"
    "xxbmBTRz01MjQ6RE9caniHlqW0xLirn5OHfXRtaGVlZ2txeoOOmqazwc7Y3dTFtqiZi35xZVtSTEhITFJbX09AMSMXExonNkVUZHRnW09FPjo6"
    "P0dRWE9JRkdKUVtRRDgvKisyPEhVY2djYWJmbHN9cmNVRzsxHBsiLjxKWVpRSkVEOisbDgwYJzdHV2Z2hpamtsbW5unZybmqmop6a1tMPS8iGR"
    "ghLjxLWmp5c3BvcHN4f4iSnai1s6ugkYFxYVFCMyQXEBYjMkFRYXB2d3l9g4uUnqm1wbanmIh6a11QRDkyLzI5Q09canmHk4NzY1RENCUXDRIg"
    "Lz5OXm17eXl8d2hZSj0wJyIlLTlGVWNygpGhsMDBtamelIqCfHh1dXZ6gIeQmqWwvcnX5N7PwLChk4R2aFtPRT04OD1FT1tURjktJSMnMT1LWW"
    "h3cWVbU01KSk5UWExCOjY3PERPW09FPjo7QEhSXl9YU1FTV15mcW1dTj8xJQ4MGCc3RlZmX1hVSjoqGgwJFyc2RlZmdoaWprbG1uXh1su8rJ2O"
    "fm9hUkU4LigoLjdEUV9ufYOAf4CCh42VnqizsKadlY+EdGVWRzotJCAjLTlHVWRpZmdpbnV+iJOeq7i7rJ2PgXNmWlBHQT9BR09ZZXKAjpWGdm"
    "dYSTotIx0gKTVDUmFwgImJg3NkVEQ1JxoSFyMxQFBfb3+Onq6+y8C0qqCYkYuHhYSGiY6Vnaawu8fT4Ovby7ysnY1+b2BSRTgvKSkuOEVSXE9E"
    "OjQyNj1HU2FufXxyaGFcWlpdXk9CNiwmJy44RVNbU01KS05VXl1SSkRCQ0hQWmZqWko7KxwMCBcmNkZWZm1oXE0+LyIYFx8sOklZaHiIl6e3x9"
    "fj18u/tKqhk4R2aFtPRDw4ODxETlpndYOSkI+Pkpaco6u1sKWakIeAenZrXVBEOTIwMjlDT11eWVdXWmBncXyIlaKvvbKkl4l9cWZdVlFPUVVc"
    "ZXB8iJaZintsXlBEOTEtLzU/TFlndoSUkoJyYlJCMiISAw4eLj5NXW19jZ2tvc3LwLeupqCal5WUlpmdo6uzvcfS1tzg18m5qZmKempbTD0vIh"
    "kZIi49TFtaUElEQkVLU15qd4SIfnZwbGlqaFlJOiwfFxgiLz5NXGFcWlteY19SRjw1MjQ6RE9calpKOiobGBcfLDpJWGh3cGFTRTguJycsNkJQ"
    "Xm18i5qqusnZ2s3AtKmelIuEfnFlW1JLSEdLUVplcH2LmJ+fn6Klq7G5s6aajoN6cmtnZWVaUEdCP0FHT1pZUEpHR0tSW2VxfoyaqLe6rZ+Th3"
    "xza2RhX2BkanJ8hpKfn5CCdGdaT0ZAPT5DTFZib32LmZKCc2NTQzQlFw4TITA/T15ufo6err3N183EvLSuqqalpKaorLK5u7y/wsfN1MrBuKiY"
    "iHhoWEg4KRkLCxkpOEhYZ15XU1JUWWFqdICNlYyFf3t5dmZWRjYmFwkMGyo6SlpqbGpqbWdYSjwwJiIlLTlHVWRcTT4vIicmLDVCT15se3ZoW0"
    "9EPDc2OkJMWGZzgpCfrr3N3NLEt6qekod+dW9qaGhgWldXWl9ncHuHk6Cur6+xtbm2taudkIN4bWRcV1VVWV1WUU9RVV1ZTUM7Nzc8RE9baHaF"
    "k6KxwLapnpOJgHl0cG9wc3mAiJKdqaWXin1xZlxUT01OUllibXiFkqCVhXZmV0g6LSMeISo2RFNicYGQoLC/z9/a0crDvrm2tbS1tbGtrKusr7"
    "O4v8a9tKykmIh4aFhIOCkZCwsZKThIWGhsZ2NiZGhud4CLl6Kak46LhnZmVkc3JxgMDhwrO0paanp6enNjU0Q1JhkSFyMxQFBgYVNFOC43NjpC"
    "TFhlc4F+cmVbUUtHRklQWGNvfImXpbTD0tnLva+hlId8cWdgWlhYW2BnZ2pudX2Hkp2qt766s66pp6WklYd6bWFXTkhFRkpRWmFfYWReUEM2LS"
    "coLjhFU2Fwf46erb3AtKmflo6Ig4B/gIOHjpafqa+kmpGHfHJqY19dXmFnb3iDj5ummYp7bF5QRDkxLjA2QE1aaHaFlKSzwtLh59/Y0s3Jxr20"
    "raahnpybnJ+kqbC5saeelo+KempbTD0uIhkZIi49TFtqenZzcnR3fYSNl6GtqKKemIh4aVpKPC4iGxwkMT9OXW18ioFxYVFCMiISAw4eLj5OXm"
    "lbT0Q8RkZJT1hibnuJiHxxZ19aV1ZZXmZveoWSn627ydfTxLanmYt+cWVaUktISEtSW2VxfYOLk52otL60rKWfmpeVlo+AcmRXS0A5NTY7RE9b"
    "aXBpWUo7LSAXGCIvPUxca3uLmqq6ysC2rKSdl5GLiIaGiIySmaGkmY6EfHVwbWxubW1wdn2Fj5qjmZCJgXRmWk9GQD4/RE1XY3B9jJqpuMfW29"
    "jV1NXQxbqwp56Xko6Mi42QlZujq6abkYiBe3dvYFJFOC4pKS44RFJgb36Fg4KDh4ySmqOtuLasopqMfW5fUUQ4LyorMTtHVWNxgJCCcmJTQzQl"
    "Fw4UITBAT19vZVtRSlZWWF5lbnmFkZOIfnVuaWZmaG1zfIWQnKi1wtDez7+woZKEdWdaTkQ8ODg9RE9baHaEk6CqtLyyp56WkIqHhYaIemtcTk"
    "A0KiUmLjlFU2JxZldHNycXCQsaKjpJWWl5iZmpucm/s6eckomCfHh2dnl9g4uUmo6Cd25mYF1cXmNpcnyHkpujmI2De3RvbGZcVVBNT1NaY215"
    "hpOhr77M0MvIxsXFxrqupJqRiYN+fHt9gIaNlZ+bj4R7cmxnZWZbT0U9ODg9RE9baHaEkpOSk5aboKiwubaqn5WMhX91Z1tPRT46Oz9HUl5reI"
    "aUhXVmV0g6LSMeISs3RVRjcnFnX1lmZmhsc3uFkJuelIuDfXl2dnh8gomSnKeyv8vY2su7rJyNfm9gUkQ4LigoLjhFUmBvfo2drLyyppuRiIF7"
    "d3V2eHZnV0g5Kh4WGCIwPk5dbWdXRzcoGAsNGyo6SlppeYmZqbnDtaickIZ8dG1pZmdpbnV+iJGEd2xhWFFNTE9UXGZxfYqYmY2Bdm1lX1xbXm"
    "JfXV5iaHB5hJCcqbfFx8G8uLa1tbawpJiNg3t0b2xrbXF3f4iTkYR4bmVdWFVWWVtSTEhITFJbZXF+i5mjoqOmqq+2vbisn5SJf3dwa2llW1NN"
    "SkpOVV5odIGOmIl6bF5QRDkxLjA3QU1baXd+dW5pdnZ3e4GJkZumqqGZkoyIhoaIi5CXn6iyvcnV4tjIuKmZiXpqWks8LiEZGSIvPUxba3qKmq"
    "m0p5uPhXtzbGhmZmluZVVFNSUWBwwbKztLW2tpWks8LiIaGyQwPk1dbHyLm6u6u62fkoZ6b2ZeWVZXWmBncXyIfG5hVUtDPTw/Rk9aZ3SCkJCD"
    "dmtgV1BMS05UXGZucXZ9hpCbprO/wbmyrammpaWnp5qNgXdtZWBcXF5iaXJ8h4h7bmJXT0hFRkpRWltYWFtgaHF8iJShr7Kztbm+xL6wopWJfX"
    "JpYVxZWVthXFpaXWNrdH+Kl56PgXNmWk9HQD5ARU1YZHB+i4N9eIaGh4uQlp6osreup6CbmJaWl5qfpa21v8nU3+fXx7enl4d3aFhIOCgZCwsZ"
    "KTlIWGh4iJiorJ6RhXluZV1YVlZZX2VVRjYmGAwPHSw8TFtrbmBSRDgvKiowOkZUYnGAj56uvbSml4l8b2NZUEpGR0tRW2VxfnVmWEs/NS4sMD"
    "lEUV5te4qJe21gVEpCPTw/Rk9aZ3SCjJOcprG9vbSrpJ6ZlpWVl5uRg3drYFdQTExOVFxmcX2BcmVXS0E5NjY7RE9baGhqb3Z+iJKeqrfCw8XI"
    "zca3qJqMf3JmXFNNSUlMUltlam1xeIGKlaGll4p9cWZcVVBOT1RbZG56h5SRjIiWlZean6Wstb7EvLWvq6impqeqrrS7wsvV3+rn18e3p5eHeG"
    "hYSDgoGQsMGik5SFhoeIiYqKWWiHtuYlhPSUZGSlFbWUo7LiIbHSYzQU9fbnVnW09FPTo6PkZRXWp4hpSjsr6un5GCdGZZTUI7Nzc8RE9baHZw"
    "YFFDNSgfHSItO0lYZ3eGg3RlV0o+My0sMDlEUV9tfIuaqbC2vLGnnpaPioaFhYeLiXttYFRKQj08P0ZPWmd0e2xdT0E1KyYnLjhFU2Jwen6Ei5"
    "SeqbXBztPV2NDAsaKThXdpXFBGPjk5PUVPW2h1gIaOl6GsraCTh3xyamRgXl9jaXB6hZCdoJuYpqWnqq6zusLL0srEvrq3tra3ur3DydDY4uv2"
    "6NjIuamZiXpqW0s9LiIZGiIvPUxba3qKmqmfkIFzZVhMQTo2NzxET1tRRDkwKywzPUlWZHN+cWVbU0xJSk1UXWdzgI2bqbi6qpuLfG1eUEI2LC"
    "cnLjhFU2FwbV1NPS4fEg0XJjVEVGR0hH5vX1BCMyceHCItO0lYaHeHlp2hqK+lmpCIgHp3dXV4fIN0ZVdKPjQtLDA5RFFfbXdnWEg5Kx4WGCIv"
    "Pk1dbHyFiY+XoKq0wMzY5NzMvK2djn9wYVNGOS8pKS84RFJgb36NnKStt7aqnpOJgHhzb25vcnd+h5Cbp6+rp7W1t7m9wsjQ2ODZ087Kx8bGx8"
    "nN0tfe5uzq6enby7usnI1+b2BSRDgvKSkvOUVSYW9+jp2pmop7bF1PQTUrJicuOEVTWk9FPjs8QUlTX2x6iHxxaGFcWVpdYmpzfoqWo7G/t6eY"
    "iHhpWUo7LCAXGCIvPk1ca2xcTDwsHQ0FFCQzQ1Njc4J8bFxMPS0eEAwXJjVFVWV0hIqNk5mhmo+EenJrZ2VlaG11b2BQQjQnHhwiLTtJWGh1ZV"
    "VFNiYWCAwbKztKWmpydXqBipOeqbXCz93Zybqqmop7a1xNPi8jGhoiLjxLWmp5iZmouMTAtKmflo6Hgn9+f4GGjJSdp7K9urfFxcbJzNHX3uXu"
    "5+Ld2dfW1tfZ3OHm5eDc2tnZ2s+/sKGShHZoW09FPTk5PUVPW2h2hJOip5eHd2hYSTorHxYYIi8+TVxbU05LTE9WX2p1go+IfnZwa2lpbHF4gI"
    "qUoKy5xramloZ2ZlZGNycXCQsaKjpKWWluXk8/MCIXFBwoN0ZVZXRzc2tbSzwsHAwGFSQ0RFRkdHh6foSLlJCEeG1kXVdVVllfZ2xcTD0tHhEM"
    "FyY1RVVldGZWRjYnGAwPHCw7S1thYmZsc32Hk5+sucfV2Mi4qJiIeWlZSTkpGgwLGSg4SFdnd4eXp7a3urmtopiPiIF9e3p8gIWMlZ+ptMDH0t"
    "XW2Nzg5uzz9PDu7Onn5uXm6eri29XRzcrJycrMxbanmYt+cWVbUkxISExSW2ZyfoyaqKWVhXVmVkY2JhYIDBsqOkpaaWJdW1tfZGx1gIyYlYyF"
    "f3t5eXyAho2WoKu3w8a2ppaGdmdXRzcnGAsNGyo6SlpeYGNURjktJiQoMj5MWmlkY2NnXk4/MCIXFR0pOEdWZmhoam92foiIem1hV05IRUZKUV"
    "pmXEw8LBwMBhUkNERUZGhpWUo7LiIbHCUyQE9TUlNXXmZxfImWo7HAztjIuKiYiHhpWUk5KRoLChgoOEdXZ3eHl6amp6uuopaMgnlzbmtqbHF3"
    "f4iTnqq3xMrY5ujr7/Tv6eXh3t3c3d/i5ubd1M3Hwb26ubm6vcC9r6GUiHxxaGBbWFhbYWhyfIiVoq+lloZ2ZlZGNycYDA4cKztLWmpxbWtrbn"
    "N6goyXoqKak46LiYmLj5Sbo6y3ws3HuKiYiHlpWks8LiIaGyQxP05PTlBVXE9EOzUzNz5JVWFaVVNUWF5URjktJiQpMz9NW1tYWFtgaHF8gHJk"
    "V0tBOTU2O0RPW15OPzAiFxUcKThHVlhYW19RRDgvKywyPEhKREJDSFBaZnKAjpyrucjTyLmqmop6a1tMPS8iGRghLTxLWml5iZeWlpiboJiMgH"
    "VsZF5bW11iaXJ8h5ShrrzD0uHw+O/n4NrV0c7NzM3P09fZ0Me/uLKuq6mpqq2xt7eqnpOIfnZva2hoa292foiTn6u3p5eIeGlZSjwuIhscJTFA"
    "Tl5tfHx7e32CiI+Yoq2vqKKempmZm56jqbG5w8fLyrqrm4x9bmBRRDgvKioxOkdFQD5BR09aUUlEQ0ZMVV5US0VDRElQWk9EOzU0OD9KVlJMSE"
    "hMUltlcXprXU5BNCslJy44RVNiVEY5LSYkKTM/TUtISEtSWk9FPjs7QEhGPDUyNDpET1xqeIeWpbTEx7yyqZ2Ofm9hUkU4LigoLTdEUV9ufYuH"
    "hoaIjJGPgnVpX1ZPS0tNU1tmcX2LmKa1vs3c7Ovi2dLLxsK/vby9wMPIzcO5samjnpuZmZqeoqivtamelIuEfnp4eHp+hIyVn6m1uqqbjH1uX1"
    "FEOC8qKzE7SFVjcnRwb3B0eYCJk56ptrexraqpqauusrOys7W4vMK/r6CSg3VnW09FPjo6P0dBNzAuMTlEUF1YVFNVWmFUSD42MzQ6RE9aUUlF"
    "REdNVk9FPTg4PUVPW2h2Z1dIOSseFhgiMD5NXVxPRDs1NDg/SkQ8ODg9RE9bU01KS09KPDAmIiUtOUZVZHOCkqGxwLywppyTi4R2aFtPRDw4OD"
    "xETlpndYF8eHZ2eH2DiHlsX1NIQDw7PkVPWmd1g5Ggr7nJ2eje1czEvbeyr62srbC0ub+3rKOblI+LiYmLjpOaoqu1q6GZk42KiIiKjpOaoqu1"
    "wL6voJGDdWdbT0U+OjtASFJea2pkYV9hZWtzfIeTn6y6wL26ubavqqajoqOlqK20u7WnmYt+cWVbU01KSk5FNysiHiMtOkhXZmRjZWlaSz4xKC"
    "MlLTlGVF9YVVRWW1JFOS8pKS84RVJgb2VVRTUlFgcMGys7S1tmWlFJRURHTUQ4LigoLjhFUmBdWltTRDUmGRIXIzFAUF9vf4+frr6yppqPhX12"
    "cW5lW1JLSEdLUVpkcHtzbGhmZmludX5zZFZIPDIsKzA4RFFfbXyLm6q2xtbd0si/tq6oo5+dnZ6gpaqxq6CWjYaAe3l5e3+FjJWeqbWvqKKdmp"
    "iYmp2iqK+4v8PEtaeYi31xZVtTTUpLTlVeaWZcVVFPUVZdZnF9iZakssHEurCooZuWlJKTlZmepa22rqGUiHxxaGFcWVpPQDAiFA4XJDNDU2Jy"
    "c3RkVUU2KBsTFyMxQE9faGVkZltMPS8iGRkiLj1MW2plVkY2JxgMDx0sPEtba2dfWFVUVks8LiEZGSIvPUxba2phUkIyIhIDDh4uPk5ebn6Onq"
    "22qZyPg3lvZ2FeXV9gWldXWl9ncHlvZV5YVlZaX2dxbl5PQDImHRsiLjtKWWh4h5entcXQ0se8sqigmZSQjY2OkZWco6CUioB3cWxpaWtwdn6I"
    "k56qt7axrKmoqKmsrqysrbCzubyuoZSHfHJpYVxaWl5ja2ZaT0dBP0FHUFpmc4GPnay7uK2jmpKMh4SCg4aKkJegqrSqnpOIfnZwa2leTj4uHg"
    "4CEiExQVFhcYFzY1NDMyMTBA0dLT1NXW10dGhYSDgpGQsLGSk4SFhoaFlKOy4iGx0mMkBPXm50bWhlZFhIOCgZCwsZKTlIWGhyYlNDNCUXDhQh"
    "MD9PX29+jp6urqCThXltYllSTk1PVFxmZ2ludXtvY1hPSUZGSlFbZWtbSzwsHQ8MGCc2RlZldYWVpbXAwcK8sKWbkouEgH19foGHjZWWin5zam"
    "JdWVlcYWhxfIiUoa68wLy5ta6nop+dnJ2gpKqxt6qek4h/d3BsamptcmpcT0M5Mi8yOURQXWt6iJentq2il42EfXh0cnN2e4KKk56ptamelYyF"
    "f3tvYFBBMSMXEhkmNERTY3KCc2NURDQlFw0SIC8+Tl5tfXhoWEg4KRkLCxkoOEhYaG1fUUQ4MCssMjxIVmRzgnx3dGhYSDgoGQsMGik5SFhodW"
    "ZXSDotIx4hKjdFU2JygZGgsKiZi31vYlZMRD49QEZPWmd0fYFzZVhMQjo2NzxET1tpW0s7KxsMBxYlNUVVZXWFlaWxsLGzsqWaj4V9dnBtbW5y"
    "eH+IjYBzZ11UTUpJTFNbZXF+i5mntcS7saigmZOPjYyNkJWbo6y0qZ6VjIV/fHp6fHRkVUc5LSMgIy06R1ZldISTo7Cjl4uBd29oZGNjZ2x0fY"
    "eTn6y1q6Kak46Cc2RVRzktJCEmLzxJWGd2hXZnWEk6LSMdICk1Q1JhcIB6altMPS8iGRkiLj1LW2p1Z1pPRT47PEBIU19seYiLh3pqW0s9LiIZ"
    "GiIvPUxba3psXlBEOTEuMDdBTVpod4aVpLKjlIV2Z1lMQDYvLTE5RFBebHt8bF5PQjYsJicuOEVTYV1NPjAiGBYeKzlIV2d3hpamoaCho6ebj4"
    "N4b2dhXl1fY2pyfIZ3al1RRj46Oj1FT1todYOSobC7sKWbkoqEf318foGGjZWfqbSropmSi4aDgoBwYVFBMiMWEBckM0JSYXGBkaComo2BdWph"
    "WlVTVFheZ3F8iJWjsKSZj4Z/eXZqXE9EOjMxNDxGUl9te4p7bF5QRDkxLS81P0xZZ3aEfm9gUkU4LikoLjhEUmBvfXFmW1NNS0tPVl9pdYKPmo"
    "1+b2BSRDgvKSkvOUVSYW9+c2ZaT0ZAPj9FTVhjcH6Mm6mvn5CAcWFSRDYpIB0jLTpJV2d2eGhYSTosHxcYIi8+TVxiU0U4LiclKzRBTl1re4qZ"
    "o5GQkZOYkoV4bWJZUk5NT1RcZnF9cWJURjowKiovOERSYG59jJyrsaWZjoR8dXBtbG5yeH+Ik56qoZaMhHx3c3Jzb19PPy8gEAAQIDBAUGBwgJ"
    "CWmJKEd2peVEtFQ0RJUFpmcn+NnKWZjYN5cWpmZGVaUEhDQURJUlxodYOKgnRnWk9GQD0+Q0xWYm98i4R2aFtPRT04OD1ET1todYR8cmliXVtb"
    "XmRsdYCMmKGShHZoW09FPTk5PUVPW2h2hH1xZlxVUE5PU1pjbnqHlKKwrZ2NfW5eTj4vIBMNFyU0RFNjc3ZmVkY2JhcJDBsqOkpaaVtPRDs2NT"
    "lBS1dkcoCPmJSBgIGEiYt9b2JWTEM+PUBGT1pndGxdTT4wJBsaIi48S1ppeYiYqKibjoJ4bmZhXVxeY2pyfIeToJaKgHZuaGRiY2ZhUUEyIxcQ"
    "FyQzQlJhcYGGhoiMfW9hVEg9NjM0OkRPXGp4h5Wcj4N3bGNcVlRVWF1XU1FTWF9oc3+FfHVwbWZcVE9NTlJZYm14hZKLfnFlW1JMSEhLUltlcX"
    "6LiH93cWxqa25zeYKMlqKnmYt+cWVbUkxISExSW2ZyfoyHfHJqZF9eX2JocHqFkJ2qt62djX1tXU09LR0NBBMjM0NSYnFyZlZGNycYDA4cKztK"
    "WmpmWlFKRkVITldibXqIj4mEcXBxdXqBdmdZTEA1Ly0xOURQXmxpWUo6KhsNCxgoN0dXZ3eGlqagkoR4bGFYUU1MT1RcZnF9ipeMgHRpYFlUUl"
    "NXXlZHOS0kICQuOkhWZXR4dnd5fXhoWks9MSgjJS05RlRjcoGRlIZ5bGBWTUdERUlRWmJhY2dtdX+DeG9nYV1dXmNfXV5hZ294g4+blIh8cWhg"
    "W1hYW2BocXyIlJWMhYB8ent9goiPmKKtr6GUiHxxaGBbWFhbYWhyfIiVk4mAeHNvbm9yd36HkJuns72uno5+bl9PQDEjFxMaJzZFVWNhYmZaSj"
    "wuIhscJTE/Tl1nZWVfWVZVV11kbXiEioF6dWJgYmVrc3BhUkM1KSAdIy06SVhnaVlJOioaCwkYJzdHV2Z2hpammYp8bmFVS0M+PD9GT1pndIKQ"
    "hHZpXVNKREJDSFBaUEQ6MzAzOkRQXWttaWZnaW50ZFVFNigbExcjMUBPX25+jo5/cWNWSkA4NDU7RE9caXJ2e4OFeGxiWVJOTU9UXGZtcHZ8hY"
    "+apZ6TiH52b2poaGpvdX6Ikp6impSPjIqLjZGWnaWuubeqnpOIfnZva2hoa292foiTn5+WjoeCf35+gYaMlJ2nsr3AsKCRgXJjVEY5LSUjJzE9"
    "S1hTUVNXXlFEOC8qKzE7R1VdV1VWWV9lZWdrcnqEiH10bGZSUFJWXWZtXk4+LyASDRclNERUY2tcTD0vIhgYIC07SllpeIiYopOEdWZYSz81Li"
    "0wOURQXm17iHxuYFNHPTUyNDpET1pQR0JAQkhQW2dmX1lXV1pgaGNTQzMjEwQNHS09TV1tfY2JeWpcTUAzKiQmLTlGVGJxgIqKfG9iVktDPj1A"
    "Rk9aZ3SCi5KbpbCpnpSLhH56eHh6foSLlJ6psKmjn5yam5ygpauzu8XBtamelIuEfnp4eHp+hIyVn6mso5yWko+OjpGVm6Kqs73Iw7SllYd4al"
    "xPRDo0MzY9SFJJREFDSFBaT0U+Ojs/R1JXTkhFRkpRWmZye4CIin1yZ15XQ0BCSFBaZl1NPS0dDQQTIzNDU2NwYVNFOC4oJy02Q1BebXyMm5+P"
    "f3BhUUM1KB8dIi07SVhndHl3aFlKPTAnIiUtOUZVXVZSUFJWXWdkWVBKR0dLUltjVEQ0JRcNEiAvPk5ebX2NhXZmVkc4Kh0VFyIwP05ebX2NhH"
    "VnWUs/NS4tMTlEUF5se4qZqLK8tauhmZKNiYiIiY2SmaGqtL64sq6rqqqsr7S6wcnSy8C1q6GZk42KiIiKjpOaoqu1ubGrpaGfnp6gpKmwt8DK"
    "1Mi5qpyNgHJmWlBJRENFS1JGPDQxMzpET1tTTUpKTlVXS0E5NTY7RE9baXeFj4F0Z1tRSDMxMzpEUF1fT0AxIxcTGyg2RVVkdGhbT0Q8Nzc7Q0"
    "1ZZnSCkaCdjX1tXU0+Lh8SDRclNURUYWVrc2RURDUnGhIXIzFAUF9lYWBhZWtmWU1DOzc3PERPW1hJOi0jHSApNUNSYXGAkIR0ZFRENCQVBgwc"
    "LDxLW2t7i4BwYVJDNSkfHSItOklYZ3aGlaW1xMG3r6ehnJmXl5mcoaOlqa60u8G+u7q6vL/DyM/W39bLwbivqKKdmZiYmp2iqK6wtLnAubSxrq"
    "2usLO4vsXN1tzOv7Gjlol8cWdeV1NSVVhJPC8mIiQtOUdVYVxaWl1dTkE0KyUnLjhFU2JxgIl6bF5RRTolISQtOUdVY1RGOS0lIygxPUtaaHhx"
    "ZVtSS0dHSlBZZG98ipemnIx8bFxMPC0dDQUUIzNDUFFWXWZiUkIyIhIDDh4uPk1TV15ncXRtX1BDNi0nKC44RVNeUEQ5MS0vNUBMWWd2hJSEdG"
    "VVRTUmFwwQHi09TFxsfIx9bV1OPi4fEg0XJTVEVGRzg5Ojs8POxb22sKypopyXlJOTlpmfpa22wMvKyszO0tfd5Ozi187FvbaxrKmoqKSgnp2e"
    "oaWqsbnCwL69vsDDx83T2+Pj1ce5rJ+Th310bGdjYmNTRDQmGRIXIzFBUGBsampnV0g5Kx4WGCIwPk1dbHyEdWZXSDouGBEXIzJBUWBcT0Q6ND"
    "M2PUhUYW9uamdnYFpXV1leZm96hpKfl5GLfm5eTz8wIhcUGyg3QkBCR1BaY1NDNCUXDhMhMD9CRElQWmZyaVlKOy0gGBgiLz1MXFpPRkA9PkNM"
    "VmJvfYuNh3doWEk7LSIcHiczQVBfb36MfGxdTT0tHQ0EEyMzQ1Njc4OTo7LC0tHFua6km5ONiISDhIaKkJigqrTAzNjc3uLm7PP27uTb08vFvb"
    "OpoZqUkI6NjpGWnKOstcDLzc7Q0tbc4uLe3NXIvLCmnJOKgnt2c3FhUUExIhICDh4uPk5ebnp1ZVVFNSUWBwwbKztLW2p6gXFiUkMzJREBDx8v"
    "P09fZlpQSURDRUtUXmpnX1pXV1pgZ2ZpbXR8hpGckomCfHhyY1RGOS0lIygyOjMwMjpEUF1XSDotIx4hKjY2MzQ6RE9camZXRzcnGAkLGio5SV"
    "lmXFRPTU5SWWJteIWGf3l1bV9RRDkwLC0zPUpXZXSDjn5uXk9AMSIXExsoNkZVZXSElKSzw9PHu66jmI6Ffnh1c3R2e4KKk56ptcLP3Orx9fTt"
    "5+Pf3NbJvbGmnJOMhYF+fX+Ch46Wn6m0wMzZ3+Ll3tjTz8zLv7Kmmo+FfXZxbm1uYlNDMyQXDhQhMEBPX29/dWVWRjYnGAwPHSw8S1tre4BwYF"
    "BAMSEXDxYjMkFQYHBnXlhUU1VaYWplWlFLR0hLUltlcXyCipKckIZ8dG1pZmdcT0Q7NTM3Oi0kICQtOUdWXlBEOTEuMDYxJyMlLTlGVGNnV0c3"
    "KBgLDRsqOkpZaWpjX11eYWdveIOCeHBqZmRkWk9GPzw9QUpUYG17iZGBcmNURjktJSMoMT5LWml4h5emtsXMv7GkmIyBeHBpZWNkZ210fYeTn6"
    "y5xtTj8e3l3tjTz83LwLOmm5CGfndxbm1vc3iAiZOeqrbD0N7f18/Jw7+8u7apnI+DeW9nYV5dX2NXSDotIx4hKzdFVGNygXhoWUo7LiIbHSYy"
    "QE9ebn2BcWJSQjMkIx8jLDhGVWRzdGxnY2NkaG9nWk5EPDg4PERPW2h2hJOfkoZ6b2ZeWVZXWlpQSURDQjMkFxAXJDJCUWFaT0ZAPj82JxoTFy"
    "MxQE9faVpLPC4iGhskMD5NXGx4cm5tbXF2fYWCdmxiW1ZUVVhcVE5LTFBXYGt2g5CVhnhqXE9EOjUzNj5IVGFvfYybqrrJxbepm46BdmtiWlVT"
    "VFheZ3F8iJWjsb/N3Ong19DJxMC9u7epnJCEeXBoYl5dX2NqcnyHk6Ctu8nX0snBurSwrKuqoJOFeW1iWVJOTU9UXFBEOTEuMDdBTVtpd4Z8bV"
    "9RRDgwKywyPEhWZHOBhHVlVkg6LTIvMjhDT1xqeIJ7dnNydHhuX1FENy4oKC44RVJhb36Ol4l8b2NZUEpHR0tSW1hUUEAwIBAAECAwQFBfZlxV"
    "UE1CMyMTBA4dLT1NXW1gUkQ4LyoqMDpGVGJxgIF+fX2AhIuGeGxgVU1HREVJUVpeW1xfZW12gY2Zm41/cmZaUElEQ0ZLVF9qd4WTobC/zr+wop"
    "OFeGtfVUxGQ0RJUVpmcn+Nm6q5x9fc08rCu7WwrauroZOGeW5jWlNPTlBVXGZxfYqXpbPCz8W8s6yloJ2bm5mLfW9iVkxEPj1ARk9aT0dBPkBF"
    "TVhkcX6Mg3VnWk9FPjs8QEhTX2x5iIl6a11QRDlBP0FGT1llcoCOioaDgoR5alpLPC4hGBkiLz1MW2t6ipGCdGZZTUM7Nzc8RE9bYVFCMiQXEB"
    "YjMkJRYXFqY19TRDQlFw4TIC8/Tl5uaFtPRT05Oj5GUV1qd4aRjo2NkJSNf3BiVUk/NzQ1O0RPXGlsb3R7g42Yo6OViHxxZ15YVFNVWmFqdYGN"
    "m6i2xcm6q5yNfnBiVUg+NzM1O0RPXGl4hpWks8PN0Ma8tKymoZ2bm5qMfnBjV01EPz5ARk9aZnSBkJ6tvMS5r6adlpGNi4uMhXZnWUxANi8tMT"
    "lEUFxVUE5PVFtkbnqHlIt9cWZbU01LS09WX2l1go+PgXNmWlBHUU9QVVxlcHuIlZmVk5KHd2dXRzgoGAoLGik5SVloeIiLfG1eUEM2LCcoLjhF"
    "U2FWRzotJCAjLTlHVmV0eHNnV0k6LSMdICk2RFJhcXFlW1NMSUpNVF1nc4CNm56dnZ+YiHlqW00/MykkJi05RlRicX6DiZCZo66sn5OHfXRsZ2"
    "RjZWlvd4GMl6SxvszGtqeXiHhpWkw+MigjJS05RlRjcoGQoK+6vsO6sKael5KOjIuNhXdoWk1BNjAuMTlEUF5se4mZqLe5raKYkIiCfXt7fIBx"
    "YVJENikgHSMtOklXZGBeX2NpcXqFkZ2Uh3xyaWJdW1teZGx1gIyYl4l9cWZdVWBfYGRqcnuGkp6opaOXh3dnV0g4KBkLDBopOUlZaXiIiHhpWU"
    "o7LCAXGCIvPU1cXVBEOTIwMjlDUF1reYd7bF5QRDkxLS82QExZZ3Z8cWhhXFlZXGJqc36KlqOtrK2llYV1ZlZHNykcFBciMD9OXm19jZeeprCy"
    "ppySiYF8eHZzc3R4fYWNl6KuusfFvbSklIR1ZVVGNygbFBciMD9PXm5+jZ2nqq+1rqOZkImDfnx7fYBxYlNENiohHiMtOkhXZnaFlaS0r6KXjI"
    "J6c25ra21xbl5OPi8gEw0XJTREU2Nvbm9yd36HkZunnpOIf3dxbGprbnN5goyWoqCTh3xza2Rwb3BzeICIkp2otbWpmYl5alpLPC4iGhojLz5M"
    "XGt7ioZ2ZlZHNycXCQsaKjpJWWZaUEdCQEJHUFpmc4COgnRnWk9GQD0/RExWYm99iH52cGtpaWxxd4CKlKCsubyzo5OEdGRURDQkFAYNHCw8TF"
    "xsfIybq7S1qJyQhXtzbWhmZmludX6Ik56ruMTBt6+noZODc2NTQzMjFAUNHS08TFxsfIyVl5ugpqOYjYN7dG9sa21xbl5PPzAhEw4XJTRDU2Nz"
    "gpKisqaYjIB2bGRfW1tdYmldTT0tHQ0EEyMzQ1Jicn5/gYaMlJ2nsqmflYyFgHx6e32BiI+Yoq2pnpOJgHl0gH+Ag4eOlZ6os7+7rJyNfm9gUk"
    "Q4LykpLzlFU2Fwf46GdmdXRzcoGAsNGyo6SlppZl1WUVBRVl1mcXyJlop9cWZcVE9NTlJZYm15hZOMhX97eXl7gIaNlqCrt8PEtKSUhHRkVUU1"
    "JhcNER4tPU1cbHyMnKy6rJ+ShXlvZV5ZVlZaX2dxfIiVorC+taqhmZKNhHRkVEQ1JRcNEh8uPk1dbX2FhYeLkZiZjYF2bWVfXFtdYmldTj4uHg"
    "4DEiIyQlJicoKSoqydkIJ2al9WT0xLTlNbX09AMSMXExonNkVVZHSEj5GVm6Kqs761q6KalI6JhoSFh4uRmKCqtKmflo6Ig5CPkJKWnKOrtb/K"
    "v7ChkoR1aFtPRT05OT5FUFxpd4WTiHlpWks8LiIaGyQwP01dbHNrZWFfYWVrc3yHk5+Th3xyamNfXV5hZ295g4+cmpOOi4mJi4+Um6Ost8HNxb"
    "WmloZ3Z1hJOy0iHB4nNEJRYG9/jp6utKWXiXtvY1hPSUZHSlFbZXJ/jJqotamelIuEfnp2Z1hJOy0iHR8oNUNRYHB3dXV4fIOLkIN2a2BXUExL"
    "TlRcX1BAMSMXEhonNURUY3ODk6Olloh6bF9TSUE8Oz5FT1pURjktJSMnMT1LWWh3h5ahpKqwuMC8sKSakIeAenZ0dXd8goqUnqm1rKSdl5Kgn5"
    "+ipquxucLL08S2p5mLfnFlW1JMSUlMU1xmcn+Mmox9bmBSRDgvKiowOkdUYnGAeXRxb3F0eYCJk56pnpOJgHhybm1ucXZ9hY+apqiinpqZmZue"
    "o6mxucPJzci5qZqLfG1eUUQ5MCwtND5KV2Z0g5Khsa6fkIFzZVhMQjo2NzxET1tpdoWUoqqekoh+dm9qaGheUUQ5MC0uNT9LWGZrZ2VlaG11fY"
    "d7bWBUSkE8PD9GT1pVRjktJSInMDxKWWh3hpaloJGCc2RWST0zLCswOURRXE9EOjQzNj1HVGFvfYybqrS4vsbAs6aajoN6cWtmZGVobXR9h5Of"
    "q7iyq6air6+vsbW6wMfP1dXLva+hlIh8cWhhW1lZXGFpcn2JlaGSg3VnW09FPTo6P0dRXWp4hoiDgH+Ag4iOlp+ptKmflo2Hgn59foCFi5Ocpr"
    "G3sa2qqamrrrK1tLS2ub3Dva6fkIJ0Z1pPRj88PUJKVWBte4mYprWqmot8bV5PQjYsJicuOEVTYXB/j56hlIh8cWhgW1hYW1pPRj88PkNLVWFk"
    "XVhVVllfZ3F8dGVXSj0zLSwwOURRXE9EOjQyNTxHU2BufIuaqZ2NfW5fT0EzJh0bIi47SllaUElEQ0VLVF5qd4SSoa++yM3HuaudkIN3bWNcV1"
    "VVWV9ncXyIlaKwvrq1sr+/v8HEyczJxsXFx8W3qp6TiH52b2toaWtwd3+Jk5+nmYt+cWVbU01JSk1UXWdzgI2Xk5CPkJOXnaSstsC1rKOclpGO"
    "jY2QlJmgqbK8xsC9urm4sqyopaSkpqqutLy0ppiKfXFmXFROTE1RV2Brd4SRn623p5eHeGhZSTosHxcYIi8+TVxse4ubmYt+cWVbUkxISExSW1"
    "RPTE1RWGFiV05IRUZKUVplcm9fUEEzJx4cIi07SVhaUEhDQkRKU11pdoORoKubi3trW0w8LB0QDBgmNkZVZV5XU1JVWWFqdYCNmqi2xMjDvrKj"
    "lYd6bWFWTkhFRUpRWmZyf42bqbjHxcHPzs/QyMK9uba1tbe6vrWpnpSMhH56eHh7f4WMlZ+qrqGUiHxxaGFcWVpdYmpzfoqWo6Kgn6Cipquyus"
    "LMwrmxqqWgnp2dn6Oor6+ytbrAxryzqqOdmZaUlZean6aut66gk4d8cmliXlxcYGZtd4KNmqe0taaWhnZmVkY2JhcJDBsqOkpaanqJmZKEdmhb"
    "T0Q9ODg9RU9bXlxdYGZkV0tBOTU2O0RPW2lsXEw8LR4QDBcmNUVVZV5XU1JUWWBpdICMmaeqm4t7a1tLOysbDAcVJTVFVWVsZ2NiZGhvd4CLl6"
    "OwvsC5s6+snY6AcWNWSkA4NTY7RE9caXeGlKOywtHR39TLwrqzrqmnpaanqq+1qp+VjIV/e3l4en6EjJSeqbWqnpOIfnZwa2lpbHF4gIqVoK2y"
    "sK+wsra6wMjQ2M/Hv7m0sK6tq6ain5+goqarsrqwpp2VjomGhIWHi5GYoKq0qp6TiH93cW1sbG90e4SNmKSwvbamloZ2ZlZHNycYDA4cKztKWm"
    "p6ipqNfm9gUkQ4LikpLjhFUmBsbXBrXU5BNCslJy44RVNia1tLPCwcDAYVJTREVGRsZmNiY2hudoCKlqKvrJyMfG1dTj4wIhgVHio5SFdndnZz"
    "cnR3fYSNl6Kturuyq6SfnJmJemtcTkA0KiUmLjlFU2JxgI+frr7O3dPIvrWspZ+al5WWmJugp5+TiX93cGtpaWtvdn6Ik56qtamelYyFf3t5eX"
    "yAho2WoKu3wsC/wMLFyc/W3eXc1c7Iv7Wro5yWkpCPkJKXnaSspJqQh4B6dnR1d3yCipSeqbSpn5WNhoF9fHx/g4mRmqSvusK3p5iIeGlaSjwu"
    "IhscJDE/Tl1tfIyZiXpqW0w9LiIZGSIuPUxbanp3Z1hIOSseFhgiMD5NXWxdTj8wIhcVHSo4R1ZmdnZzcnN3fIOMlqGsua6fj4BxYlNFOS4mJS"
    "o0QE5ca3qFg4KEh4ySmqOtuLiupZ2WkIyKhnZmV0g4Kh0VGCIwP05dbXyMnKy8y9vIvbKonpaQi4eFhoiMkZiViX1yaWFcWVlbYWhxfIiUoa+1"
    "q6Kak46LiYmLj5Sbo623wsrQz9DR1Nne5ODc2tjLv7OpnpWOh4OAf4CDiI6Wn5qOg3lxa2ZkZWhtdH2Hk5+rtaujm5WQjYyMjpKYn6ewusG2rK"
    "KajH1uX1FEOC8qKzE7R1VjcYCQmIh4aFhIOCkZCwsZKThIWGh4dWVVRTUlFgcMGys7S1tqYlRGOS0mJSozQE1canJvbnBzeYCJk56qtrClnJSF"
    "d2lbT0Q7NjU5QEtXZHKAj5OSk5aboaaprrSsopiPh4F9enp0ZFVFNSUVBwwcKztLW2t7i5uru8rUvrKmm5GIgXt3dnZ4fYOLjH9yZlxTTElJTF"
    "JbZXF+i5mntrivqKKempmZm56jpaeqr7W8xM3X4eTi29bRzcrJwrWpnZKIgHlzcG9wdHmAiZOQg3dtY1xXVFVZX2dxfIiVorC5sKqkn52bnJ6h"
    "pq20vcK2qp+VjYV/dWdbT0U+Ojs/R1Jea3iGlZiIeGhYSDgpGQsLGSk4SFhoeHVlVkY2JxgMDx0sO0tba2lcT0Q7NTQ4QEpWY2ljX15gZGpzfI"
    "eToK2kmY+Gf3lyZlpRSkZFSE5XYW16h5WjnZiVlJSWmp+mopaLgXlybWpqbGVVRTYmGAwQHSw8TFxre4ubq7vLy7Wom5CFe3NsaGZmaW51fYV3"
    "aVxQRj45OT1FT1todYSSobC/vrexraqlnpqXlZaXm6CmrrfBy9bd1M3Hwb26ubmrnpKGfHJqZGBfYGRrc3yHh3ltYVZOR0VFSlFaZnJ/jZupuL"
    "+4s6+sq6yusbW7wsa5rJ+UiX93cGtpZVtTTUpKTlVeaHSBjpyZinpqW0w9LiIZGSIvPUxbanp4aFlKOy4iGx0mMkBPXm5yZlpRSUVER01WYGRb"
    "VFBOUFVcZnF9iZelmY2DeXFqZmRlX1lVVVdcZG14g5CclY6JhoSEh4uRmJiLf3VrY15bWl1iWUo7LiIcHSYzQVBfbn6Nna28zMKsnpGFeW5lXV"
    "hWVllfZ3F8cGFTRjkvKSkvOERSYG9+jZysu8W8sqeelpCKh4WGiIyRmKGqtMDL0Me/uLKuq6mpo5WIfHBlXFVRT1FVXWZxfYBxY1ZKQDg1NjtE"
    "T1xpd4aUo7PCx8K/vLu8vcC+ure2sKKViX1yaWFcWVlbYVxaWl1ja3R/ipeUjIZ+b2BSRTguKSkvOEVSYG9+fG1fUUQ4MCssMjxIVmRzfHFnX1"
    "hVVFZcY2RYTkVAPkFHT1pmc4GPnI+Dd2xjXFZUVVhfZWVna3J6g46Zj4d/enZ0dXd8goqPgXVpXlVPS0pNU1tRRDkwKywzPUlWZXOCkaGwv8i6"
    "pZaIe25iWE9JRkZKUVtlcmtcTD4vIxoaIi48S1pqeYmZqLK2sqabkYiBe3d1dnh9g4uUnqm1wcO5samjnpuZmZqOgHJlWU9GQT9BR1BaZnN6a1"
    "xOQDQqJSYuOUVTYnGAkJ+vvs7SzszLw7u0r6uopqaajX9yZ1xTTUlJTFJbZWptcXiBipWQhn53cm9oW09FPTg4PUVPW2h2hIN1Z1pPRT47O0BI"
    "U19seYd9dG1oZWRmamlbTkI4MS4yOURQXWx6iZSGeWxgVk1HREVJUVpmcnqAh5CZjoN5cWpmZGVobXR9h3lrXlJIQDs6PkVPWk9FPzs8QUlTX2"
    "x6iJeltMTCs5+QgXNlWExCOjY3PERPW2lpWUk5KRoMCxkoOEhXZ3eHl6Cjpqebj4V7c2xoZmZpbnV9h5Oeq7i3rKOblI+LiYmLh3lqXE9DOTIv"
    "MjlEUF1rdmZXRzgqHRUXIjA/Tl1tfYycrLzM29TJv7atpqCbmJaWlIV3aVxQRj45OT1FT1todYCGjpeQhXpwaGJfXl9bUkxISExSW2ZxfouLfX"
    "FlW1NNS0tPVl9pdYKPioJ8d3V0dnJjVEU4KyIfIy06SFdmdYSOf3FjVko/ODQ1O0RPXGl3hpWcj4N3bGNcV1RVWF9ncXxyY1VIPDIrKy84RFFc"
    "U05LTFBWX2p2gpCerLrJva6ai3tsXU9CNSwmJy44RVNhaVlJOSkaCwoYKDhHV2d3h4+Qk5edkYV5bmVdWFZWWV9ncXyIlaKwq6CWjYaAfHl5e3"
    "9zZFVGOSwjHyMtOkhWZXRkVEU1JRUHDBwrO0tba3uLm6u7y9bJvrOpoJiRjIiGh4l/cGFTRjowKikvOERSYG99jZyUhnpuY1pTT05QVVxbWFhb"
    "YGhxfIiUlId8cmliXVtbXmRsdYCMmJiRi4eEhH9vX1BAMSIVDxckM0NSYnKCiXlqXE0/MyokJi05RlRicYCQlYd5bGBWTUdERUpRWmZybV5PQD"
    "IlHBsiLjxKWWJdW1xfZWx2gYyZprPBybmpl4d3aFhJOiwfFxgiLz5NXGtbTD0vIhkYIS48S1ppeYGAgYOIj4h7bmJYT0lGRkpRW2Vyf4yaqaCU"
    "ioB4cWxpaWtwcGBRQTIjFg8XJDNCUmFxZVVFNiYXDBAdLTxMXGt7i5uru8vMv7OnnJOKgnx4d3d5e2tcTT4wIxoaIi48S1pqeYmZjH5wY1dNRT"
    "8+QEZPWmZoam92foiTnp6TiH93cWxqa25zeYKMlqKmn5qWlI5+bl5OPi4fDwIRITFBUWFxgYV2ZlZHOCodFRciMD9OXm19jY5/cWNWSkA4NDY7"
    "RE9caWpbSzsrHA8MGCc2RlZmbWtrbnN6goyXo6+8yca2p5WFdmZWRjYmFwgMGyo6SlpqYVJFOC4oKC43RFFfbnRxcHF0eYCBc2VYTEE6Njc8RE"
    "9baXeFlKOWin5zamJdWllcYWhfTz8vHw8BESEwQFBgcGhZSjsuIhwdJjNBUF9ufo2drb3Hw7apnJGGfHRtaWdnaW5pWUk5KhoMCxkoOEdXZ3eH"
    "lYZ3aFpNQTcwLjE5RFBebHh+hIuUnqmpnpWMhYB8ent9gYiPmKKttK6ppp+Pf3BgUEEyIxcRGCU0Q1NjcoKEdGRURDQkFQYMHCw8S1tre4uJem"
    "pcTUAzKiUmLjlGVGJqWko6KxsMCBYmNkZVZXV7e36CiJCZo665xdLFtaWWhnZmVkY3JxgMDhwrO0taamhbT0Q8ODg8RE5aZ2tlYWBhZWtze2xd"
    "T0E1KyYnLjhFU2Fwf4+bjYBzZ11UTUpJTFNbYFFBMiMXERclM0JSYnFtX1FEOTArLTM9SVdlc4KRobC6t7atoJOGenBmX1lXV1pgaFlJOSkaCw"
    "oYKDdHV2d3h4mBcmJTRTcqIR4jLTpIV2NqcnyHk6CttauimpSPjIqLjZGWnaWuucO9ubGhkoJzZFVHOS0kISUvO0lYZ3aFhHRlVUU1JhcMEB4t"
    "PUxcbHyMhnZmV0c4Kh0VFyIwP05dbF1NPi8iGBYeKzpJWGd3hIOEhoqQmKCqtMDMxbWmmIh4aVlKPC4iGxwlMT9OXVpaXFtSS0hHS1FaZGZdVl"
    "FQUVZdZnFoWEk6Kx8WGCIvPk1cbHyLlIZ4al1RRj86Oj1FT1tVRzktJCElLjpIV2Z1dGdaT0U/OzxBSVRgbHqIl6avq6imppiKfHBkWVBKR0dL"
    "UltbTD0vIhkYIS08S1ppeXl5e29fTz8wIRQOFyU0Q09UXGZxfYqXpbO4sKmjn5yam5ygpauzu8XPzMS1pZaHeWpcT0Q6MzE0O0ZSX217iod3aF"
    "hJOy0iHB4nM0FQX29+joR0ZFRENCUVBgwcLDtLW2tiU0U4LicmKzVBT11seHVzdHd7goqTnqm1wse3p5uMfW5fUUQ4LyorMTtIVE5KSk1TW1pX"
    "V1pfZ2ZaUEdCQEJHUFpmZlZGNiYWCAwbKjpKWmp6io+AcWJURjowKiovOERSXVBEOjMwMzpFUV5sen1xZlxTTktMUFdganaDkJ6moJuYlpaRgn"
    "RmWU1DOzc3PERPW1JFOC4oKC03Q1FfbmxpaWtuXk4+Lh4OAxIiMj1ARk9aZ3SCkJ6tvL64sq6rqqqsr7S6wcnR1dbJuqucjoBzZlpQSENBQ0lS"
    "XGh1gpCLfG1fUUQ5MCwtMz1KV2V0g5KEdWVVRTYmFwwQHi08TFxsaVtPRDw2NjpBS1dlcGllY2RnbXR9h5Ofq7nGuqqgkYN1Z1tPRT46Oz9IUU"
    "c/Ojo+RU9bZ2dpbmtdUEQ5MjAyOURQXWZWRjcnGAwOHCs7S1pqeoqLfGxdTT8wJBsaIi48S1paUEhCQEJIUVtndIGHfHJpYl1bXF9lbHaBjJmg"
    "mJGMiIaHiXxtX1BDNy0nKC44RVJbT0Q8ODc8Q05aZ2JcWVlcYV9QQDEjFxIZJi8tMTlEUF5se4qZqLjHxsG+u7q6vL/DyMjGxcXGycCypJaJfH"
    "FmXVdSUVNYX2hzfouYkYJ0Z1pPRj88PUFKVGBte4mHgndoWEo7LiIcHiczQVBfb3JlWlFKRkZJT1dia2JaVVNUWF5ncXyIlaOxv76vp5iLfXFl"
    "W1NNSktOVEc7MSsqLzhEUV9ueXRlVkc5LSQgJC05R1ZlWUo8LiIbHCUyQE5ebX2MiXlpWko6KhsNCxgoN0dXZl1WUlBSV15ncn2Kk4h/d3Fta2"
    "tuc3qDjJeck4qCfHh3d3l4aVlKOy0gGBgiLz1FT1tSS0dHS1FaZFxUTUlJTFJbVUY5LSUiJikgHSMtOklXZ3aGlaW0xNTRzcvKyszHwby4trW1"
    "trm+uayfk4d9c2xmYmFjZ211fomVoZiKfXFmXFROS0xQV2BrdoN/eHNwbV9RRDkwLC0zPUlXZXR8cWdfWVZVWF1la19VTEZDRElRWmZyf42bqr"
    "jAtZ6UjIR8cmlhXFpaXU4/MSQbGiIuPEpaaXlxYVFCMiQXEBckMkJRYV9RRDgvKisyPEhVY3KBkIl5aVlJOioaCwkXJzdHV2RlZWFgYmZsdH2I"
    "lJ+VjYaAfXt7foKIkJmckYZ8dG1pZ2dpbmdXRzcnGAoLGikvOERSYFpXV1pfZ1xQRj46OT1FT1tPRDo0Mi8gEw0XJTREVGNzg5Ojs8PS4N3b08"
    "rBubKtqaalpaeqr7W1qZ6TiYF6dXJxcnZ7gouVoJeNhH13cmliXltcX2VtdoF7cmpkYF9gWk9GPzs8QUlUYG16hH11bmlmZWdscGJVST43MzU7"
    "RE9caXiGlaSztamTiH52b2toaGpqalpKOisbDgwYJzdHVmZ2cGBQQDAgEAAQIDBAUGBnW09FPjo7QEhSXmt5h5WLe2tcTD0vIhgXIC07SlZUVV"
    "hfZ3F1eoGKlJ+qopuUkIyLi42Rl56gk4Z6cGZfWVdXWmBnV0c3KBgLDRoaIi48S1pqZ2dpbmJURjowKiovOERSWlBIQz0tHQ0EEyMzQ1NicoKS"
    "orLC0uLe0se9tKuknpmWlZWXm6Cmrqyhl46GgHx6ent/hYyVnpeLgHduaGRiY2drbG90e4N7b2VcVVBPUVVcVE5LTFBXYGp2fnZvamhoam92eG"
    "laTD4yKCQmLTlGVGNygZCgr6ueiHxyaGFbWFhbYGhaSjoqGgwJFyc2RlZmdnFhUUIyJBcQFyQyQlFhcWVbU01KS05VXml0gY6cjn9wYVNFOC4o"
    "Jy02Q01HREVJUVpmcn+Nl6CqtbCpo5+cm5udoaammIp8cGRZUEpHR0tSW1pLPC4iGhoMCxkoOEdXZ3d3eWxcTT4wIxsaIi48S1peV09AMSMXEx"
    "snNkVVZHSEk6Ozw9Pg08e8saeelo+KhoWFh4uRmKGhlYqBeHFtampscHZ+iJONgHRqYVlUUlNXXmdxfIl/cmVZTkZBP0FHUFpdW1xfZW12fHFo"
    "YFtYWFtgaHFlVUY3KBwUFyIwP09ebn2Nna2ilH5yZltSTEhITFJbXE0+LyIYFx8sOklZaHh0ZVZHOS0kICQtOUdWZXRyaWFcWlpeY2t0f4uXop"
    "OFdmhbT0Q8Nzc7Q0o/ODQ1O0RPXGl3hpWks8G+uLOvrKurqKSioJGCdGZZTUM7Nzc8RE9bUkQ4LykaCwoYKDdHV2d3h3lpWUk6KhsNCxkoN0dX"
    "Z2NURjktJSMnMT1LWmh4h5amtcXV18q9saWakIiAend1dXh8g4qUl4p/dGpjXVpaXGFocnyIhHdqXlNLRUJESVBaZnKAeGpcTkI4MS8yOURQXW"
    "tsb3R6fnFlW1JLSEhMUltlY1NDMyQUBQ0dLDxMXGx8jJyomox2aFtPRT05OT1FT1tTRTguJycsNkJQXm18eWtdUEQ5MjAyOURQXWt5f3dwbGpq"
    "bXJ5gYuWoaiajH5xZVtSS0dHSk0/MykkJi05RlRicYCQn6++zcfCuK+mn5mVkpGMfG1fUEM3LScoLjhFU1tPRT0vIhkYIS08S1ppeYl5aVlJOS"
    "oaCwoYJzdHV2dqXE9EOjQzNj1IVGFvfYybqrnJ2M/BtKeaj4R6cmtnZWVobXV9h46BdGhdVU5KSk1TW2Vxfn1uYVNHPTYzNDpET1xqeHNkVUY4"
    "LCIfIy06SFZldX6ChHZoW09EPTg4PUVPW2RURDUmFw0SHy49TV1tfYycopOEb2FSRTkvKSkvOEVSW09EPDc2OkJMWGVzgoBzZlpQR0JAQkdQWm"
    "ZzgIyFf3x6en2Bh46XoayvopWIfHFnYFpXV1ZHOCkdFRciMD9OXm19jZysvMzCt6yimZGKhYKBgnhpWUo7LSAYGCIvPUxcW1JFOC4oKC03Q1Ff"
    "bn2Ke2tcTD0vIhkYIC07SllpcmZaUElEQ0VLVF5qd4SSoa++zdbHuauekIR4bWRdV1VWWV9ncXyGeGpdUUc/Ojo+RU9bZ3V3aFlLPTEnIyUtOU"
    "ZUY3JwYFBBMSIVDxckM0JSYnGBjX5vYFJEOC4pKS44RVJgWEk7LSIdHyg1Q1FgcH+Pnp2NfmtbTD0vIhkZIi49S1tbUUpHRklQWGNve4mJfHFm"
    "XVZRUFFWXWZxfImWlI+LioqMkJWcpK64r6Wbkoh+dW5pZ2RURDQkFQYMHCw8TFtre4ubq7vFuKyglYuDe3ZzcXJ1Z1dHNycYCgsaKjlJWWhbT0"
    "Q8ODc8Q05aZ3WDjn9wYVJFOC4oJy03Q1FfbnxxZ15XVFNVWmFqdYCNmqi2xNPQwbKkloh6bWFXTkhFRkpRWmZyf3FjVUc7MSsqLzhEUV9udGRU"
    "RTYnGhMXIzFAT19ub19PPy8fDwERITFBUWBwgIl6altLPS4iGRkiLj1MW15RRDkwLC41P0tYZnWEk6KainpoWEg5KRkMCxkoOEhYZ19aVlZZXm"
    "VveYWSk4d8c2tlYWBhZWtzfIeTn6Oem5qanJ+kq7K7saWZjoR8dXBtbG5lVUU1JhcMEB4tPUxcbHyMnKu7vK+ilYl/dW1nY2FiZmdXRzcoGAsN"
    "Gyo6SllpZVtSS0dHS1FaZHB9ipOEdmhbT0Q8Nzc7Q01ZZnSCfXRsZ2NiZGhvd4CLl6Owvszay7ytno+AcmRXS0E5NTY7RE9baXdtXU4/MSQcGi"
    "IuPEpaaXJiUkIzIxMEDh0tPU1dbXBgUUEyIxcRGCUzQ1JicoGIeGhYSDgpGQsLGSk4SFhnWk9GPzw9Q0tVYW58ipinmIh4aFhIOSkZCwsZKDhI"
    "WGhuaWZmaG1ze4WQnJ6TiYB5dHFwcXR5gImTnqmyrquqqqyvs7nAtaibjoJ4bmZhXVxeY1hJOy0iHB4nNEJQX29+jp6tvbSmmYt/c2hfWFNRU1"
    "deWks8LiIaGyQwPk1cbHFoYFpXV1pfZ3B7h5OajH5xZVtSS0dHSlFZZHB8ioqCe3ZzcnR4fYSNl6KtusbU2Mi4qZmKemtdTkE0KyUnLjhFU2Jx"
    "alpKOiscDgwYJzdHVmZzY1NENCUXDhMgLz9OXm5zZFVHOS0kISUuO0hXZnWEiHhoWEg4KRkLCxkpOEhYaGZcVE9MTVFYYWx3hJGfqJiIeGpbTD"
    "0vIhkZIi48S1tqenl2dnh8gomSnKepn5aPiIOAf4CDiI+Wn6m0wL27urq7vsLIvK6fkoR4bGFYUU1MT1RcUUQ5MCwtND5KV2V0g5KhsL2un5GD"
    "dWhcUklEQUNIUFpSRDgvKiowOkZUYnF+dW9qZ2dpbnV9h5GdopSIfHFoYFpXV1lfZnB6hpOXkIqGg4KEh4ySmqOtuMTQ3dXGtqaWhndnV0g5Kx"
    "4WGCIwPk1dbGpaSjoqGgwJFyc2RlZmdmdXSTotIx0gKTZEUmFxeWtdUEQ6MzEzO0VRXmx6iYl6altMPS4iGRkiLz1MW2pyaWNeXF1gZm53go6a"
    "p6mZinpvYFJFOC4oKC44RFJgb36IhoaHi4+UmqKrtayknZeTkI+Qk5edpKy2wMvNy8rKy87SxbanmIp8bmFVS0M+PD9GT1pPRj88PUJKVGBte4"
    "mXprW4qJmKe21fUkY8NDEzOkRPW09FPTk6PkZRXWp3hoR+eXd3eX2DipOdqKuek4h+dW5pZ2dpbnR8hpGdpZ6ZlZOSk5aboaiwusTP2uTUxbWl"
    "lYV1ZVVFNSUWBwwbKztLW2tsXE0+LyIYFx8sOklZaHhsXlBEOTEtLzZATFlndoBzZlpQSEJBQ0hRW2d0gpCNfm9gUkU4LikpLzhFUmBvfnhybm"
    "xtcHV8hI6ZpLGsnY1+dmhbT0U9ODg8RE9baHWEgX17enyAhYyVnqm0sqymo6CfoKOmrLK6w8zW3drZ2tvd0cGyopOEdWZYSz81Li0wOURRXFRO"
    "TExQV2BrdoOQnqy7tKSVhXZnWEk8LyYiJC05R1VbU0xJSk1UXWdzgI2SjYmHh4mMj5Sboqu1qZ6Ui4N9eXd3eX2CipOdp7OtqKWjoqOmqq+2vs"
    "bQ2uXl1cW1pZWFdWVWRjYnGAwPHSw8S1trcGFTRTguJycsNkJQXm18dGdaT0ZAPT9ETFZib32JfHFmXVZSUVJXXmdyfoqYkoR2aFtPRT04OD1F"
    "T1todoR/e3l5e3+EipGapK+7saGThH5xZVtSS0hIS1JbZXF+eXJta2pscXd/iJOeqre7trKwr7CytrvByNDZ4uzq6err3s6+rp+Pf3BhUUM1KB"
    "8dIi07SVhiXltcX2VtdoGNmaa0wrKikoJzY1NENCYZEhcjMUFQYGFcWVlcYmpzfomWkIiCfnt7fICFjZWfqbSqoZmSjImHh4iMkZigqbO+vLi0"
    "s7Kztbm+xMzU3ebo5tbGtqeXh3hoWUo7LiIbHSYyQE9ebnZoW09EPDc2OkJMWGVzgX1xZlxUT01OUllibXmFk4d9c2tlYmBiZmx0foiUoZmLfn"
    "FlW1JMSEhMUltmcX53cGtpaWtvdn6Ik56qt7aomYuHfHFoYFtYWFtgaHF8dWtkXltaXWJpcnyHlKGuvMXCwL/AwsXKz9bd5u/5+vn57NzMvKyc"
    "jX1tXU0+Lh8SDRclNURUZG1rbG90e4ONmKOwvcGxoZGBcWFRQTEiEgIOHi4+Tl5ua2lpbHF3gImUjIJ6c25ra21xd3+Ik56qt6+noZyYl5aYm6"
    "Cmrba/ysvHxMPCw8XJzdPa3NrZ2NrZybmqm4t8bV9RRDgwKywyPEhWZHN+cmVbUUpHRklQWGNve4mHfHJqY19dXmFnb3mDj5yTiYF6dXFwcnV6"
    "goqUn6uhlIh8cWhgW1hYW2BocXxyaWFcWVlbYWhxfIiUoa+soZeOeXJtampqaGhqb3V+dWleVk9LSk1TW2VxfYuYprXD0tDP0NLV2d7k6/P8//"
    "///OzczLysnIx8bFxMPC0dDQUUIzNDU2Nze3x+g4mQmaOuusbBsaKSgnJiU0MzJBcOFCIwQE9fb3t5eXuAho2WjIB2bGRfW1tdYmlyfIeUoK68"
    "tbCrqKamqKuvtbvDzNbb19TS0tPV2NvV0M3KycnKzM2+r6CRg3VnWk9FPjs8QEhTX2x5iHxxZ19aVlZZXmVveYWSk4mAeHJubW5xdn2Fj5qmoJ"
    "ePiYSBgIGEiZCYoau2q56TiH52b2poaGpvdn5yZ1xTTUlJTFJbZXF+i5mnoZWLgWtjXVpaXGFpcnyEeWteUkhAOzs+RU9aZ3WDkaCvvs3c3+Dh"
    "5Ojt8/n///////zs3c29rZ2Nfm5eTz8wIhcUGyg3RlVldYSMjpKXnqawusXQw7OklIV1ZldIOi0jHiIrN0VUY3KCiYmLj5SbkIJ2al9WUExLTl"
    "NcZnF9ipimtMO/u7i2tri6vsPK0dni6ubk4uLj3NTNxsG9urm5urzAw7WmmIp9cWZbU01LS09WX2l1goF6dXFuaWZmaG1ze4WQnJ+WjYeCfn1+"
    "gIWLk5ymsa2knZiUkZCRlJeYnKGnr7WpnpSLhH56eHh6foR3aVxQRj45OT1FT1todYOSoZeLf3ReVU5LSk1TW2VxfnJkVkg8MiwrLzhEUV9ufI"
    "ybqrrJ2ejw8fT3/P////359fLx7t/Pv6+gkIFyY1RGOS0lIygyPkxaaXiIl56hpqy0uLu/xMa3p5iJemxeUEQ5MS4wN0FNW2l3hpWZm56jl4h6"
    "bF9TSUE8Oz5FT1pndIKRoK6+zcrIxsbHys3S2N/n5OLh4uPj2c/Gv7iyraqpqaqtsbe8rqGUh3xyaWJdW1teZGx1gH10bGZiYGFla3N8gYmSnK"
    "aso5yWkY6NjZCUmaCpsry6s6mgmJGMiIeHiYySmaGqtauhmZONioiIio1/cGFTRjowKikvOERSYG99jZyOgXRoUkc/Ozo+RU9bZ3VtXk9AMiUc"
    "GyIuO0pZaHiIl6e3xtbm9v//////+/Tu6ebj4eDh0sOzpJWGeGlcT0Q7NTM3PkhUYm9+jZyrqqimpqirsLW8vK2ej4FzZlpPR0E+QEVNWGRxfo"
    "ybqaqtoJGCc2RWST0zLCswOURRX218i5qqucnY19bW19nd4eHb19TS0dLT1s3DubGpo56bmZmanaKor7eqnpOIf3dxbGtrbnN5gn1xZ15XUlBS"
    "Vl1mcXyJlqSyubGqpaCenZ2fo6ivtr+/s6edk4qCfXl3d3l9g4uUnqm1r6ihnZmYmJmLe2tcTT4wIxoaIi48S1pqeYmVh3lrXkc7MSsqLzhEUV"
    "9ua1tLOywcDwwYJzZGVmZ1hZWltcXV5fX////+9e3m39rW09HQ0dPHuaqbjX9yZlpRSURDRkxUX2t4hZOhoJuYlpaYnKGnrrezpZeJfXFmXFVQ"
    "Tk9UW2RueoeUorC6rZ2Nfm5fUEEzJh0bIi47SlloeIeXprbG1ubm5ufp4NjSzMjEwsHCxMfBtqyjm5SPi4mJi46TmqKrtKmflYyFgHx6e32CiI"
    "F0Z1tQSEJAQkhQWmZzgI6dq7q/ubSwrq2tr7K3vLu6tqmdkYZ8dG5pZ2dqbnV+iJOeq7i2sKypqKiZiXlpWUk5KhoMCxkoOEdXZ3eHkIFyY1U/"
    "MSUcGyIuPEpZaWpaSjsrGwwIFiY2RVVldYWVpbXF1eX1///78eff19HLx8PBwMHDxr+xo5WIfHFnXlhUU1VaYmt2gY6bmJGMiIaGiYySmaGqta"
    "2gk4d8c2pkYF5fY2lxeoWRnaq4u6ubi3trW0w8LB0QDBgmNkVVZXWFlaW1xNTk9PDl3NLKw724tLKxsrS3tquglo2GgHt5eXt/hIyUnqm1q6Ka"
    "lI+MiouMjYl6bF5QRDozMDM6RFBda3mIl6a1xcjDwL69vbq0sKyrqqygk4Z6cGZfWldXWmBocXyIlKKvvcC8ubiomIl5aVlJOSkaCwoYKDdHV2"
    "d3h4x8bV1OOyscDgwYJzdGVmZsXU0+LyIYFh4rOUhYZ3eHlqa2xtbm9f/67+Ta0cnCvLe0sbCxs7e7uayfk4d9dG1nZGNlaW94gYyYkoqCfHh2"
    "d3l9g4uUnqm1qp6TiYB5c29ub3J3foeRnKezwLqrm4t7a1tLOysbDAcVJTVFVWV1hJSktMTU5PDk2c/FvbWuqaWioaKkqKyglImAd3FsaWlrcH"
    "Z+iJOeqq+kmpGJg398fH2BdWZXSDouJCAkLTlHVmR0g5OissHR08/FvLOrpaCdm5qcmIp8cGRZUUpHR0tSW2VxfoyaqLfFy8m6qpqKe2tbTD0v"
    "IhkYIS08S1ppeYmKempaSzoqGwwIFyY2RlZmcWJTRTguJyYrNUFPXWx7ipmpucjY6Pf77+PYzsS7tK2opKGhoaOnrLO1qZ6TioJ7dnRzdXh+hY"
    "6YkYZ8dG1pZ2dpbnV+iJOeqp+UioF6dXFwcXR6gYmTnaeyvsq8rJyMfG1dTj4wIhgVHSo5SFdndoaWprXF1eXl2c7DuK+noJqVkpGSlJielol+"
    "c2piXFlZXGFocXyIlKGkmI6Ee3RvbGxucnFiUkIzJBcRFyMyQVFgcICQoLC/z8/Eua+lnZaRjYuKjI+CdGZZTUM7Nzc8RE9baHaEk6KxwNDMvK"
    "2djn9vYVJFOC4oKC03Q1Ffbn2MinpqWko+LyIYFx8sOklYaHdpW09EOzY2OUFLV2RygY+erbzM2+v68eTYzMK3rqaemZSSkZGUmJ6lrbSqoJiQ"
    "ioaEg4SIjZObkoZ6b2ZfWVdXWmBocXyIlaCUiH10bGZiYGJla3N9h5OfrLrFu66fj4BxYlNFOS4mJSo0QE5ca3qJmai4yNfn3M/Dt6yimZGLho"
    "OBgoWJj42Ac2ddVE1JSUxTW2VxfouZmo6Cd25mYF1cXmNpYFBAMCARAQ8fLz9PX29/j5+vv8/Fua2imI+Ign17e3yAfW5fUUM3LScoLjhFUmFw"
    "f46drbzMwLWropOEdmhbT0Q8ODc8Q05aZ3WDkYt8bFxNRTguJyYsNUJPXmx7cmVaUUpGRUhPV2JueoiWpLPC0ODv9efazsK2q6GYkIqFgoGBhI"
    "mPl6CqtK2ln5mWk5OQj5CTl4p8b2RZUEpHR0tSW2VxfoyXin1yZ15XUlBSVl1mcXyJlqSyua+km5OFd2lcT0Q7NjU5QEpWZHGAjp2svMva4NLF"
    "uKyhloyDfHZzcnJ1eoGGd2pdUUY+Ojk9RU9baHWDkpGEd2thWFFNTE5UXGFSQjMkFw8WIzJBUWBwgJCgr7/JvK+il4yCenNua2ttcXdpWko7LS"
    "AYGSIvPUxca3uKmqq6wbWqn5WMhH5xZVtSS0dHS1FaZHB9ipiPf3BhU09EPDc2OkJMWGVzgXxxZ19ZVlVYXWRueISRnqu5yNbl9O3f0cS3q5+V"
    "i4J7dXJxcnV6gYmTnqm0qZ+WjoiDgH+Ag4iCdGZZTUM7Nzc8RE9baHaFj4F0Z1tRSENAQkhQWmZzgI6dq6+jmI6FfnlyZlpRSkVFSE5WYW16h5"
    "WjssHQ39jKva+ilop/dm5nY2JjZmx0fXFiVEY6MCoqLzhEUmBufYyJe25hVUpCPTw/Rk9aVkg6LSMfIyw5R1Vkc4OSorLAvrOlmIyAdWxkXltb"
    "XWJpZ1dHNycYCgsaKjlJWWl5iZmpubirn5OIf3Zva2hoYFpXV1pfZ3B7hpOglIV3aVtbUUpGRklPWGJue4mHfXVuaGZlZ2xyeoSPm6e0wc/d6/"
    "Tm18m7rqGViX51bGZiYWJma3N9h5OfqZ6TiYB5dHFvcXR5fG1fUEM2LScoLjhFU2Fwf4l6bF5RRTozMDM6RFBda3mIl6akmIyCeHBpZWNkX1lV"
    "VVdcZG14g5Cdq7nH1uHSw7WnmYx/c2lgWFRSU1deZnFsXE0+MCQbGiIuPEtaaXmJg3RmWEo+NC4sMDlEUV1QRDkyLzI5Q09canmHlqa0sK6rnY"
    "+CdWpfVk9LS05TW2ZXRzcoGQsNGyo6SVlpeYmZqbmvopWIfXJoYVtYWFtgZ2dpbnV9hpGdqZqMf3JlZ19ZVlZYXmVueYWRlIuDfHh1dXd7gYiR"
    "m6WxvcrX5fPu39HCtKaYi35yaF9XU1FSVl1mcXyJlp+Th3xza2VhX2Fla3NpWUo7LSAYGCIvPUxca3uEdWZXSDouJSEkLTlHVWR0g5Kim46Cdm"
    "tiW1ZTVFheZWVna3F6g46aprPBztzbzL2uoJGDdmldUkpEQkNIUFpmaVlJOiobDQsYKDdHV2d3h39vYFFCNCgfHCItO0lYWlBHQT9BR09ZZXKA"
    "jpyppKCenpaIemxfU0lBPDs+RU9aWks8LiIaGyMwPk1cbHuLm6q3qJqMf3JmW1NMSUlMUltlcX2DipOdqLCilYh8cXVuaWZmaGxze4WQm6GYkY"
    "yIhYWHio+WnqexvMjU4O356drLvK2ekIJ1aFxRSUNBQ0hQWmZzgI6WiXxwZl1WUVBRVl1mZ1dHNycYCQsaKjlJWWl5gXFiUkMzJRgRFyMyQVFg"
    "cICQoJOFeGtfVUxGQ0VJUVpmcnqAh5CapbC9ydfk18i4qZqLfG5gUkY8NTI0OkRPXGlZSTkqGgsKGCc3R1dnd4Z8bF1NPS4fEQ0XJjVFVGRdVl"
    "FPUVVcZXB8iJaim5WRjo6PgnNkVkk8MiwrMDhEUV9SRDgvKiowOkZUYnB/j56tsaKThHZoW09FPTk5PUVPW2h2hJKgqbO4q56Th36DfXh2dnd7"
    "gYmRm6aupqCbl5WVlpmepKu0vcjT3ur39ebWx7eomYp7bF9RRTs0MTM6RE9danmIjoBzZlpPR0JAQkdQWmZXRzcoGAsNGyo6SllpeYBwYFBAMC"
    "ERAQ8fLz9PX29/j5yNfnBiVUk/NzQ1O0RPXGl4g4uUnqm1wc7c5NTEtKWVhnZnWEo8MCYiJS05RlVkXEw9LyIYGCAtO0pZaXiIfGxcTDwsHA0F"
    "FCQ0RFRja2RgX2BkanJ8hpKdlIyGgX9+f31uXk9BMiYdGyIuO0pZW09FPTk6PkZQXGl3hZSjsqydjn5vYVNFOS8pKS84RFJgb36NnKy7wbWpnp"
    "SLkYyIhoWHio2TmaGrtbWvqqelpaaprbO5wcrU3un1//Lj08O0pJSFdWZXSTsvJSEkLTlHVWRzg4h5a11PQzkyMDI5RFBdWks8LiIaGyQwPk1c"
    "bHuBcWJSQjMkFw8WIzJBUGBwgJCXiHlpW0w/MikkJi05RlRjbnV9h5Oeq7jG1OLSwrKikoNzY1RENSYZEhcjMUBQX2FTRTguKCctN0NQX218iX"
    "1uXk4/MCIXFBwpN0ZWZXV0cG9wc3mAiJKbkId+d3Jvbm9za1tLPCwdDwwYJjZGVWVbUkxJSU1UXGdzgI2bqbipmop6a1tMPS8iGhkiLjxLW2p6"
    "iZmpucjAtaqhmIyEfnp4eHp+hIuUnqm1vrq3tbW2ubzCyM/X4Or1/Pzx4dHBsaGSgnJiU0M0JRgRFyMyQVBgcICDdGVWRzktIyAkLTpHVmBSRD"
    "gvKiowOkZUYnGAhHRlVkg6LSMfIyw5RlVkc4OSlIV1ZVZGNykcFBciMD9PWV9ncXyIlaKwvszb0cGxoZGBcmJSQjIiEgMOHi4+Tl5oW09EPDc3"
    "O0NNWWZ0f3l2cmNURjktJiQpMj9MW2p4dXN0d3uCipOdkIV6cGljX15gZGpbSzsrGwwHFiU1RVVlZ2FcWVlcYmlzfomWo7C4qJiIeGhYSTkpGg"
    "wLGSg4SFhod4eXp7fHwbWpn5V+dm9raGhrb3Z+iJOeqrfFxsXFxsjM0Nbd5e3t7Ozs7uDQwLChkYFxYVFBMSERAg8fLz9PXm5+gHFhUUIyIxYQ"
    "FyQyQlFhW09FPTk6PkZRXWp3hol6a11QRDkyLzI5Q09caniHlpODc2NTQzQkFAUNHCw8RkpRWmVyf4yaqbfG1dLCsqKSgnJjU0M0JRcOFCEwP0"
    "9fZ2VbUktHR0pQWWRweXFqZmRlXE9EOzU0Nz9JVWJwaWVjZGdtdH2Hk4d6bmRaVE9OUFVcXU4+MCIYFh4qOUhXWFhbYGhpbHB3gImUoKy5uKiY"
    "iHhoWEk5KRkLCxkoOEhYZ3eHl6e3xbirn5OIcmhhW1hYW2BocXyIlKGvvcvV1dbY2+Dl6eTg3dzc3d7h0cGxoZGBcmJSQzMkFw8VIjFAUGBvf3"
    "9vX1BAMCAQABAgMEBQYGVbU0xJSk1UXWdzgI2PgXNmWlBHQT9BRk9ZZXKAjpyUhHRkVEU1JhcNER8uNTY7RE9baXeFlKOywdHTxLSklIV1ZldI"
    "Oi0jHiEqN0VTWldXWmBaV1dZX2Zwd2xjW1ZUVVhaUUlFREZMVWBrYlpVU1RYXmdxfIh+cGRYTUVAPkBHT1pTRTguJiUqNEBOS0hIS1JbZXF+hY"
    "2WoKu2wrmpmop6a1tMPS8iGRkhLjxLWmp5iZmpuL2vopWIfGZbUkxISExSW2VxfouZp7bF1OPm6Ovn4NrU0M7MzM3P0tPDs6OUhHVmVkg6LSMf"
    "Iis4RlRjc4KAcWFRQjIkFxAXJDNCUWFxaGFcWVlcYmpzfoqWl4l9cWZdVVFPUFVcZXB8iJWjloZ3Z1hJOy0iHB8oKyYnLjhFU2JxgI+err7N1s"
    "e3qJiJemxeUEQ5MS4wN0FNUUpHR0tSW2VnaW10eWxgVk1HREVJUVpYVFRWW2JrX1VMRkNESVFaZnJ/d2laTUE3MC4xOURQW09EOzY1OUBLRDw4"
    "ODxET1todoSToqy2wcu8rJ2Nfm9gUkU4LigoLjhEUmBufo2crLu2qJqMfnJbT0U9OTk9RU9baHaEkqGwv8/e7urh2dHLxcG+vLy9v8PHv7WnmI"
    "l6a11QRDkyLzE4Qk5baXiHg3RlVkc5LSQgJC06R1ZldHZwa2lpbHF3gIqUoKCTh3xza2RgX2BkanJ8hpKeqZqKe21eUUQ5MCwuKx4WGCIvPk1d"
    "bHyMm6u7y9rLvK2ej4F0ZlpPRkA+P0VNTUM7Nzc8RE9baHZ8f3FjVko/ODQ1O0RPXGRjZWpwYlVJPjczNTtET1xpeHJjVEU3KyEeIy06SFdaUU"
    "pGRUhORDguKCguOEVSYW9+jp2svMzPwLGik4R2aFtPRDw4ODxETlpndYOSobC+saKThHZoUkU5LykpLzhEUmBvfo2crLvL2+je1MvDvLaxrqys"
    "ra+zubOonpWOgXNmWk9HQT9ARk5ZZHF/jIZ5a11QRDoyMDM6RFBda3qFf3t5eXuAho2WoKupnpOJgHl0cG9wc3iAiJKdqK6fkIJ0Z1pPRj88NS"
    "YWCAwbKztKWmp6ipqqusra0MKzpZeKfXFmXFVQTk9TUUM3LScoLjhFUmFwf3lqW00/MykkJi05RlRicXV4aVpMPjIoJCYtOUZUY3JvX09AMCEU"
    "DhclNENTYl9ZVVVXSzwuIRkZIi89TFtreoqaqbnJy7+0qJmMfnFlW1JLSEhLUlplcX2Lmae0rqqdjn5vYUw9LyIaGSIuPUtbanqJmam5yNjc0s"
    "e+ta6nop6cnJ2gpKqonZKIf3hzcGZdVVBPUFRbZG97h353cm9mWlBHQkBCR1BaZnOBj46LiYmLj5Sbo6y3tKmflo6Ig4B/gIOHjpWeqLOsopiK"
    "fXFmXFRPRjYnGAwPHCw7S1tre4qaqrrK2tfIu62gk4d8cmpkX15fWko7LSAYGSIvPUxca3t2ZlZHOCkdFRciMD9OXm19dWVVRjcoHBQXIjA/T1"
    "5ubl5OPi4eDgMSIjJCUWFtaGVlWEg4KBkLCxkpOUlYaHiImKi4yMC0qZ6Ui4N8cWhgW1hYWmBncXuHlKGtpZ+bl4p6a1tIOSkaDAsZKDhIWGh4"
    "h5ent8fX0sa7saifmJOPjYyNkJWbnpKGe3JqZGBfYGRgXmBjaXF7hXpxaWNfXmBdVlFQUVZdZnF9iZeempmZm56jqa+xtbq2rKSdl5KQj5CSlZ"
    "eaoKasoZaMg3x3cmljWUo7LiIbHCUyQE9ebX2NnKy8zNve0MO2qp6TiYB4c29uZ1dHNycYCgsaKTlJWWl5dGRURDQkFQYMHCw8TFtre3NjU0Mz"
    "JBQFDR0sPExcbG9gUEAxIxcSGSY1RFNjc3h1Z1hIOCgZCwwaKTlJWWh4iJiouMS3qp6Sh351b2poaGpoZ2pudX2Hkp6on5eQi4iGeGhYSDkpGQ"
    "sLGSg4SFhod4eXp7fH1Me7r6WbkoqEf318foGGjZWIe3BlXFVQT1FVXWZvc3h/h3puZFtUT05QVVxhYGFla3N9h5OgraqpqaWhn56foqarsrqw"
    "pp2VjomGhIWHi5GYoJaKf3ZuZ2NiY19RRDgvKywyPEhWZHKBkKCvv87e5tnMwLSpn5aOh4J/d2dXRzcoGQsNGyo6SVlpeXRlVUU1JhcMEB4tPU"
    "xcbHx0ZFRENSYXDRIfLj1NXW1zZFVHOS0lIiYwPEpYZ3aGempbSzwuIhkaIi89TFtreoqaqrm8r6GUh3xxZ2BaWFhbYGhxfIOLlJ6nnJKJgnx4"
    "dnZoWEw9LyIZGSEuPEtaanqJmam5yMu+saWZjoR8dXBtbG5yeH+If3JlWU9GQT9BR1BaZnOBjH5xZFhNRUA+QUdPWmZxdHqBiZOeqrSro5yWko"
    "+PkJKXnaSspZqQh4B6dnR1d3yCipSMf3RpYFhUUlNXWk9FPjs7QEhTXmt5h5altMPS4e/j18vAtayjnJaRiXlqWks8LiIaGyMwPk1cbHt3aFhJ"
    "Oy0iHB4nNEJQX29+d2dYSTstIh0fKDVDUWBweGpcT0Q6NDI1PEZSX218in5vYFJEOC8pKS85RVNhcH+Ona28tqeZi35xZVpSS0hIS1JbZXF+jJ"
    "monJCFfHNtaGZmaVtSRTguKCguOERSYG9+jZysu8vDtaibjoJ4bmZgXVxeY2lyfHhqXE9DODEvMjlEUF1reoZ3aVtNQTcwLjE5RFBebHqIj5eg"
    "qrOonpWNh4J/f4CDiI6Wn5qOg3pxa2dlZWhtdH2Hg3ZpXVNKREJDSFBaU01KS09WXml1go+dq7nI1+b17eHWzMK5sKadlY19bmBSRDgvKSowOk"
    "ZTYnB/fG1fUUQ5MCwtND5KV2V0g3ttXlFEOTAsLjU/S1hmdYByZlpQSENCREpSXWl1g5GEdWhbT0U9OTk9RVBbaXaFk6Kxv7ChkoN1Z1pORDw4"
    "OD1ET1todoSTm5KFem9mXllWV1pfW09EPTg4PEROWmd1hJKhsL/LvK6fkoR4bGFYUU1MT1RcZnFzZFVGOCwjHyMtOkhWZXWBcmNURTcrIh4jLT"
    "pIV2Z1hYqQmKConZKIf3hzcG9wc3mAiZOQg3dtZFxXVVVZX2dxfHxuYFNHPDUyNDpET1xdWlteZGt1gIuYpbLAz93s+vLk1sm8sKWakIeAenVo"
    "W09FPTk6PkZQXGl3hYJ0Z1pPRj88PUJKVGBte4mCdGdaT0Y/PD1DS1VhbnyJfHFmXldTUVNYX2lzf4yZi35xZVtSTElJTFNbZnJ/jJqot7usnI"
    "1+b2BSRDguKCguOEVSYG9+ho2JfG9jWVBKRkdLUU9bUktISEtSWmVxfouZp7bExbanmIp8bmFVS0M+PD9GT1pncGBQQTEjFQ8XJDNCUmJxf29f"
    "T0AwIhQOFyQzQ1Nicnd7goqTnpKGe3JqZGBfYGRrc3yHh3ptYVZOSEVFSlFaZnJ3Z1hKPDAmIiUtOUZVZGprbXJ5gouWoq67yNbk8vnr3M7As6"
    "aajoN6cWtnZWVbUkxJSU1TXGdzf42KfXFmXFROTExQV2BrdoOQin1xZlxUT0xNUVhhbHeEkYd9c2xmYmFjZ211f4qVoZSIfHFoYVtYWVthaXJ9"
    "iJWisL64qZmJempaSzwuIRkZIi89TFtrcXd/gnNmWU1COzc3PERFU2BbWFhaYGdxfIeUoa+9y8GxopOEdWZYSz81LiwwOURRXm1fTz8vHw8BES"
    "ExQVBgcH5uXk4+Lh4OAhIiMUFRYWRnbXR9h5OIe29lXFVQT1FVXWZxfYBxZFZKQDk1NjtET1xpc2NURDUmGRIXIzFAUF9ve32Bh4+Yoq24xNHe"
    "7Prz5NXHuaudkIN3bWNcV1VVWV9cWVlcYmlzfYmWlId8cmliXltcX2VtdoGNmZOHfHJpY15cXWBmbneCjpqTioF6dXJxc3Z8g4yVoKqek4h+dm"
    "9raGhrcHZ/iJOfq7jFt6eXh3doWEg4KBkLCxkpOUhYXWJpcnxtXlBCNiwnJy44Pk1camhoam91foeSnqq3xM6+rp6Pf3BgUUM1KB8dIi07SVhn"
    "YFFBMiMXERglM0NSYnJ/b2BQQTEjFxIZJjREU1RUWF5ncXyIf3JlWU5GQT9BR1BaZnN6a1xOQDQqJSYuOUVTYnFiUkIyIhIDDh4uPk5ebn2NkJ"
    "adpa64w8/V3ebv7t/QwbKjlYd6bWFWTkhFRUpRWmZpbHB3f4mUoJ6TiH93cW1rbG90e4ONmKOek4h/eHJubG1wdXyEjpmkoJePiYWCgYKGipGZ"
    "oqy1qZ6UjIR+enh4en+FjJWfqrXCx7enl4d3aFhIOCgZCwwaKTlJS05TXGZxaFlKOywfFxgiLzpKWml4d3p+hIuUnqm0wM3MvKycjX1tXU0+Lh"
    "8SDRclNURUZGRVRzktJCElLjpIV2Z1dnNkVUc5LSQiJi88SUZERUlRWmZyf3hqXE5CODEvMjlEUF1rdmdXSDkqHRUYIjA+Tl1tY1NDNCUXDhQh"
    "MD9PX25+jp6lq6+xtbrAx9DZ4uray7ysnY6AcWNWSkA5NTY7RE9caXd/hY2WoKupn5WNhoB9e3x+g4mQmaOupZuSioR/fXx9f4SKkZqkr62lnp"
    "iUkpGSlZmfp6+zuLWroZmTjoqIiIqOk5edpKy2wMi5qZmJempbSz0uIhkaIi89PDs/RU9aZ2ZWRjcnFwkMGio6SlpqeoeJjZKZoaq0v8vXzLys"
    "nIx8bFxMPCwdDQUUJDNDU2NrXVBEOjMxMzpFUV5samZkZVxPRDozMTQ8Rj83NDU7RE9caXdzZFVGOCwiHyMtOkhWZXRlVUU1JRUHDBsrO0tba2"
    "ZXSDotIx4hKjdFU2JygZGgn56foqarsrrCzNbh18e4qJmJemtcTkA0KiUmLjlFU2JxgI+bo6y2taujm5WQjYuMjpKXnqaupZmOhHx1cG1sbnJ4"
    "f4iTnqq2s62opKKhoZ2bm5yfo6mwtKqflo+IhIGAgYOIj5afqbTAu6ycjX5vYFJEOC8pKS85MywrMDlEUV9mV0c3JxgMDhsrP05dbHyLmZyhp6"
    "+3ur7Dys29rZ2Nfm5eTz8wIhcUGyg3RlVlc2ZaUEhCQUNIUVtnY1xXVFVYWlBIQ0FEST8yKSQmLTlGVGNycGBQQTEiFQ8XJDNCUmJxZVVFNiYY"
    "DBAdLDxMW2tsXlBEOTEuMDdBTVpod4aVko+Oj5KXnKSstsDL1tXFtaWWhnZnV0g5Kh0VGCIwP05dbXyMnKy5v8K4sKmkn5ybl5STk5aZn5uOgn"
    "huZmBdXF5jaXJ8h5Ogrbu6r6ael5KOi4uMkJSboqqek4mBeXRxcHF0eYGJk56ptrasoZKEdmhbT0U9OTk9MyYdHCIuO0pZaFpLPC4iGhskMUdU"
    "YnGAj5+ppqWlp6qvtbzEv6+gkIFyY1RGOS0lJCgyPkxaaXhxZl1WUlBSV15nYFZNR0RFSVFaV1NRU0Y3KRwUFyIwP05ebm9fTz8vHw8BESExQV"
    "FhbGhZSjsuIhsdJjNBUF9udGZaT0ZAPj9FTVdjcH6Mh4J/f4CDiI6Wn6m0wMzUxLSklIR0ZVVFNSUVBwwcKztLW2t7i5urra+zuLmupJuTjYiE"
    "g4OGipCShHhsYVhRTUxPVFxmcX2KmKa0rqOZkImCfnx7fYCGjZWfk4d9c2tlYWBhZWtzfIeTn6yqn5aNhX5xZVtSTEhJPCwdEAwYJjZFVWVfUU"
    "Q4LyorMTtRXWp4hpWemZaVlZeboKaut8GzpJWGeGlcT0Q7NTM3PklVYnB+fXNrZWJgYmZsY1ZKQDg0NTtET1xiYVRENCQUBQ0cLDxMXGxwYFFB"
    "MiMXERglNENSXFxeX1FEOTArLDM9SVZkc31xZlxVUE5PU1pjbnqGf3hzcG9wc3mAiZOeqrbD0MS0pZWFdWVVRTYmGAwQHSw8TFxre4ubnJ2gpK"
    "quo5iOhX54dXN0dnuCinxuYVVLQz48P0ZPWmd0gpCfrqOXjYN6c29sa21xd3+Ik4l9cWZdVlFQUVZdZnF8iZakn5SJf3dwa2loYFtYSzsrHAwH"
    "FSU1RVVlZ1tPRT46Oj9HXWh0gI6Wj4qHhYWHi5GYoaq0uaqbjX9yZlpRSURDRkxVX2t4hYmBenVxcHJ1alxNQDMqJSYuOUZUYmRURTUmFw0RHy"
    "49TV1sc2RVRzktJCElLjtIUU1MTlRaT0U+OzxBSVNfbHqHfHJqZF9eX2JocHqEe3JqZGBfYGRqc3yHk6CtusjGtqaXh3doWUo7LiIcHSYzQVBf"
    "bn6NjIyNkJWbo5iMgXhvaWVjZGdtdH11ZlhLPzUuLDA5RFFebXuKmaaZjYF2bWVfXFtdYmlyfIeBc2ZaUEdCQEJHUFpmc4CPnZaJfXNpYlxZWV"
    "xhXU4/MCIYFR0qOUhXZ3FlW1NNSkpOVGp0foqRiIB7d3V1eHyDi5SeqbWxo5WIfHFnXlhUU1VaYmt2gY6Xj4mEgYCBdmZXRzgqHRUXIjA/Tl1n"
    "WEk7LSIcHyg0QlFgb3lrXVBEOjMxNDtFSkI9PD9GT1pTTktMUFZfanaCkImAeHNvbm5yd36Ge29lXFVQT1FVXWZxfYmXpLPBybmqmot8bV9RRD"
    "kwKywzPUlWZXOCf3x8fYGGjZWOgXVrYlpVU1RYXmdxcGBRQzUoHx0iLTtJWGd2hpaekIN2amBXUExLTlRcZnF9eWtdUEQ6MzAyOURQXWt5iJeN"
    "f3NnXFNNSUlMUltTRTkuJiUqNEBOXGt6cmhhXFpaXWJ4gIqPhHpybGdlZmhudX2Hk56ruKufk4d9dG1nZGNlaXB4gYyYpJ2YlJGQhHRkVEQ0JR"
    "UGDBwsPEtba15RRDkwLC40PkpYZnSAc2ZaUEhCQUNISj40LSwwOURRXl1bW19kbHaAjJSLhH56eHh6foSLf3JlWU5GQT9BR1BaZnOBj52su8q9"
    "rqCRgnRnWk9FPzs8QUlTX2x6dW9tbG5yeH+IhXhrX1RMRkNESVFaZm1dTT4uHxINFyU1RFRkdISTl4l6bWBUSUE8Oz9GT1pndHRlVkc6LSQgJC"
    "05R1ZldIOThXdpXFBGPjk5PUVPW09EOzY1OUBKVmNxgH52cGxpamxxho6RhHhuZF1YVVZZX2dxfIiVoq6jmI6Ffnh1c3RzdXh+hY6Yo66qoZmS"
    "jYR1ZVVFNSYXDBAeLTxMXGxnWk9GPzw9QkpVYW57iXxxZl1WUlFSUUI0Jx4cIi07SVhna2tuc3qCjJKIfnZvamhoam92fnhqXE5CODEvMjlEUF"
    "1reomYp7bGw7SmmIp9cWZcU05LTFBWX2p2bmZgXVxeY2lyfH5vYlRIPjczNTtET1xpXEw8LB0NBRQkM0NTY3ODk5KCc2VXST0zLSwwOURRX21x"
    "YVFCMyQXEBckMkJRYXGAjn9wYlNGOjAqKS84RFJaUUpFRUhOVmFteoeMhX97eXp8gJWWiHpuYldOSEVGSlFaZXJ/jJqkmIyBeG9pZWNkZ210fY"
    "eTn6ypnpSLhH56d2hYSTsuIhweJzNBUF9vcWZcVE5MTVFYYWt3hJGHfXNrZWJhXE09LR4RDRcmNUVVZHR7foKIkJSIfHFoYFtYWFtgaHFzZFVG"
    "OCwiHyMtOkhWZXWElKOzw8q8rqCUh3xyaWJdW1xfZWx2a2FYUU1MTlRcZnF4aVpMPjIoIyUtOUZUY15PPzAiFxQbKDdGVWV1hJSOfm9fUEEzJx"
    "4cIi47SllocGBQQDAgEAAQIDBAUGBvf4t7a1xNPjAjGhoiLjxLWl9ZVVVXXGNtd4OQmpOOi4mJi4+ej4ByZFdLQTk1NjtET1tpd4WUm46BdWti"
    "WlVTVFheZ3F8iJWjnpKHfnVvamhoX1FEOTAsLTM9SldldHxyaWNeXF1gZm53go6ak4mBenVxbFxMPCwcDQYUJDREVGR0hI2Rl5mLfnFlW1JMSE"
    "hMUltlcGBQQTEiFQ8XJDNCUmJygZGhscHHu6+lm5KIf3dxbWtrbnN6bmFVS0I9PD9GT1pndGVVRjcoGxQXIjA/T15jVEY5LSUkKDI+TFppeIiX"
    "i3xsXEw8LR4QDBcmNkVVZXFhUUIyJBcQFiQyQlFhcYCJeWlZSTkqGg0LGSg4R1dnaGVlZ2txeoOOmqainpuZmZufmYp7bF1OQTUrJicuOEVTYn"
    "GAj5OFeGtfVExGQ0RJUFpmcn+Nm5SHfHFnYFpYWFtaT0Y/PDxBSlRgbXqIf3dybmxsb3R7hI6YpKCXj4mEfW1eTj8wIhcUHCk4R1ZmdYWVoKGS"
    "hHZoW09FPTg4PUVPW2hfTz8vHw8BESExQVFhcYCQoLDAvrGlmY6EfHVwbWxucnh/dWZYSz40LiwwOURRXm1jU0MzIxQFDR0tPExcaVxPRDs1Mz"
    "c+SVVicH6Nm4t7a1tLOywcDAYVJTVEVGR0ZVZHOS0kICQtOUdWZXSDiXlpWUk5KRoLChgoN0dXZ3d1dHZ6gIeQmqWwsa2qqamrqZaHd2dYSDkr"
    "HhYYIjA+TV1sfIyNfm9iVEg+NzM1O0RPXGp4hpWLfnFlWlJLSEhLUltUTktMUFdganaDkI2GgX18fH+DiZGapK+tpJ2YkIFxYlRGOS0mJCkzP0"
    "1banmImKedjX5vYFJFOC4pKS44RVJgYFFBMiMXERglNENSYnKCkaGxwbWom46CeG5mYF1cXmNpcm9gUUI0KB8cIi07SVhnZFRENSUXDRIfLj5N"
    "XW1mWlFJRENGTFVfa3iFk5yMfW1dTj8wIhcVHSo4R1dmdmtdUEQ5MjAyOUNQXWt5iIp7a1xMPS8iGRggLTtKWml5hYSGiY6VnaawusG9urm5s6"
    "aVhXVlVUU1JhYIDBsrO0taanqKiHhpWkw+MigjJS05RlRjcoGQhHVnWk5EPDg4PURPW11bXF9lbXaBjZmblZCNjIyOkpifpKmwubOspJWGd2lc"
    "T0Q7NTQ4P0lVYnB/jZypmYp6altMPS4iGRkiLj1MW2RVRzktJCElLjtJV2Z1hZSks7yun5KEeGxhWFFNTE9UXGZtXU09Lh8RDRcmNUVUZGdYST"
    "stIh0fKDVDUWFwcWdeWFRTVVpia3aBjpufkIBxYlRGOS4mJSozQE1ca3pzZlpQR0JAQkdQWmZzgI6Of3BhUkU4LigoLTdDUV9ufYyTkI+Qk5ed"
    "pKy2wL61rKWfi4V1ZlZGNicYDA8dLDtLW2t7ioR1ZVVGNygbFBciMD9PXm5+jX5vYFJEOC4oKC44RVJga2xvdHqDjZijqqSfmJKOjIuNkJWbo6"
    "u1uKmbjX9yZlpRSUVER01VYGx5hpSiqJiIeGhYSDgpGQsLGSk4SFhoXVBEOjMxNDtFUV5se4mYqLe2p5iKfG5hVUtDPjw/Rk9aZ1xMPCwcDQUU"
    "JDREU2NtXlFEOTAtLjU/S1hmdX10bWdkY2VpcHiBjJiko5SGd2lcT0Q7NjU4QEpWY3F/fHFmXVZRUFFWXWZxfImHgHp2aFtPRDw4NztDTlpndI"
    "OIg4B/gIOIj5afqbSyqJ+XkHt4dmhZSjsuIhsdJjJAT15tfY2Dc2NTQzMjFAUNHS08TFxsfIl6alpLPC4hGRkiLz1MW2t6foOJkJmjrqSakYmD"
    "f3x7fYGGjZWfqbSwo5WIfHFnXlhVVFZbYmx2go+cqqiYiHhoWEg4KRkLCxkpOEhYaGZaUEhCQUNJUVxndIKQnq2qpqKThHVmWEs/NS4tMDlEUV"
    "5eTj8wIhcUHCk3RlZldGdaT0Y/PD5DS1VhbnyKgnt2dHN1eH6FjpijrqmbjX9yZlpRSkVER01WYWx5h4d8c2tlYWBhZWtzfIeDenJrZ2VlW1JL"
    "R0dKUVpkcH2AeXRxcHF0eYCJk56pppuRiYFsaGZmX1FEODArLDI8SFZkcoF+e3RkVEQ1JRcNEh8uPk1dbX2Hd2hYSDgoGQsLGSk5SFhoeIiSl5"
    "6msKSYjYN7dG9sbG1xd3+Ik56qt6ufk4d9dG1nZGRmanB5go2ZpbKpmYp6altMPS4iGRkiLj1MW2pxZl1WUlFSV15ncn6KmKWhm5eUj39wYFFD"
    "NSgfHSItO0lYY1RGOS0mJCkyP0xbanlxZlxUT0xNUVhhbHiEkpCKhoSDhIiNk5ukrrmwopWIfHFnX1lVVFdcY2x3g4+TiYB5dHFvcXR5gImDeG"
    "1kXFdVVVlfWldXWl9ncHt8c2tlYWBhZWtzfIeTn5uQhXtzXlhWVllaT0U+OztASFNfbHlzbmtrZ1hJOy0iHR8oNUNRYXB/h3hoWEg4KBkLDBop"
    "OUhYaHiImKassqeajYF3bWVgXFxeYmlyfIeToK61qZ6TioJ8d3R0dXl/ho+Zo6+on5eNfm9gUkU4LikpLjhFUmBvfXNrZWJhYmZsdH6JlKGbk4"
    "yHhIN9bV1NPi4fEg0XJTVEVGRcT0Q7NTQ3P0lVYnB+fHJpY15cXWFmbniCjpufmZaTk5SXnKKpsbvFuKufk4d9dG1oZWRma3F5g46Zn5aPiIOA"
    "f4CDiI6Hem1hV05IRUZKUVpmZ2ludH18cWZdVlFQUVZdZnF8iZaRhXluZU9JRkZKUVtTTUtLT1ZfaXVsZV9cW11eUEQ5MC0uNT9LWGZ1hIl6al"
    "tLPS4iGRoiLz1MW2t6ipqjoqKfkYN3a2BXUU1MTlRcZnF9ipimtLSqoJiQi4aEhIWIjZScpa+nnJKJgnx2aFtPRT04OD1FT1todoSBenVycXJ1"
    "e4KKlJ+XjoV+eHRzc2xcTDwtHQ0FFCMzQ1NjZlpRSUVERkxVX2t4hoh/eHJubG1wdXyEjpmlrqmlo6Okp6uwt7m6vcG1qZ6UioJ8d3V0dnp/h4"
    "+ZpKyknZeTkI+Qk5ePgHJkV0tAOTU2O0RPW2l3fYOAc2ZaUEdCQEJHUFpmc4CPiXtuY1hCOjY3PERPW11aW15kbHVqX1dQTEtOU1pPRj88PkNL"
    "VWFufIqNfm9gUkQ4LykpLzlFUmFvfo6Wk5KSlYl7bWBUSkI9PD9GT1pndIKQn669t66mn5qWlJSVmJyiqrKonJCFfHNtaGZlW1JMSEhMUltlcX"
    "6Lj4mEgYCChYmQmKGXjIF3b2llY2RnXk8/MCIXFBsoN0ZVZXFnXlhUU1ZbYmt2go6VjYaBfnx9f4SKkpulsLu4tbOztLOuq6mpq62yt7SqoJiR"
    "i4eEhIaJjpWdprC6sqymoqCfoKKZiXprXE5ANColJi45RVNicYCIeWtdUEQ5MjAyOURQXWt5iIFzZVhMNSwmJy44RVNhamttcnlsX1RJQTw7P0"
    "VPWlRPTE1RWGFseISSkoR2aFtPRT05OT1FT1todoSLhoOCg4WDdGVXSj40LSwwOURRXm18i5qpucS7tK6ppqSjpaersbitn5KFem9mXllWV1pf"
    "W1hYW2BocXyIlJ2YlJGQkZSYnqWbjoF1amFaVVNUWF5URjktJSMoMj5MWml4dG1nZGNlanB4goyYo5uVkI2MjY+TmZ+osbvGyMO6saqkn5uamZ"
    "ueoqiwt66mn5qWlJSVmJ2jqq+zuL66trKwr7CmloZ2Z1dIOSoeFRgiMD5OXW18g3RlVkc5LSQgJC05R1ZldIN7bF5PQiwfFxgiLz5NXGx7fYFz"
    "ZVdJPTMtKzA5RFFfXlxdYWZueIKOm5mLfnFlW1JMSEhMUltmcn6EfHdzcnN2e29gUUI0Jx4cIi07SVhnd4aWprbFycO9ubW0s7S3u8C0pZeJfG"
    "9jWFBJRkdLUVtlaGpvdn6Ik56rp6OhoJ+cmpqbk4V3al9UTEZDRElQWk9EOzUzNz5IVGJwfoJ7d3RzdXl+ho6Yo6+qpKCdnJyfoqeutb7Ex8K3"
    "raSclY+MiomLjpSaoqu1tK6ppqSkoZ2bm5yfo6mwuMLCvbStpJSFdWVVRTUlFQcMGys7S1tre4BxYVFCMiQXEBckMkJRYXGAeGhYSTomFwgMGy"
    "o6Slpqeop+bl9QQTMmHRwiLjtKWWhsbXB1fISOmaWhlIh8cWhgW1hYW2FocnyAdm5oZGJjZmxsXE09LR4RDRcmNUVVZHSElKS0xNTRzMjFxMPE"
    "x8q9rp+QgnNmWE1COjY3PERPW2h2foSLlJ6pta2knJWQjIqKi4x+b2FUSD42MzU7RE9aUUlEQ0ZMVF9reIWQioaEg4WIjZSbpa+6ubOwraysrr"
    "K1s7KytLe3rKGXjoaAfHp6e3+FjJWeqbW6r6ael5KOi4uMkJSboqu1urCnnpeShXVlVUY2JhgMEB0sPExba3t/cGBQQDAgEAAQIDBAUGBwgHZm"
    "VkY2JxgMDhwrO0paanqKe2tcTDwtHRAMFyY2RVVldX1/hIqSm6Wwqp6TiH52b2toaGtvdn6AdGlgWVRSU1deZlxMPCwcDQYUJDREVGR0hJSjs8"
    "PT4NvY1dTTy8O8tqqbi3xtXlBCNiwnJy44RVNhcH+OmaGrtayhl46HgXx6enx/eGlaTD4yKCMlLTlGVF5YVFNVWmJrdoGOm5qWlJOUl5qcn6Op"
    "sLjBv728ta+ppaOioqSoraGVioF4cW1qamxwdn6Ik56qrqOZkImCfnx7fYCGjZWfqa6jmZGJg354aFlKOy4iGx0mM0FPX259gHFhUUIyJBcQFy"
    "QyQlFhcYB2ZlZGNy4iGxwlMT9OXW18i3trW0s7KxwMBxUlNUVVZHSEj5OZoKixu7WpnpSLhH56eHh6foSEdmldU0pFQkNIUFpeTj8wIhcUHCk4"
    "R1ZmdYWVpbTE1OTr59zRx761raeil4h4aFlJOiwfFxgiLz5NXGx7i5uqt62hlYuBeHJtampscHRlVUY2KBsTFyIxQE9eZ2RjZWlweIGMmKSlnZ"
    "aRjYuKjI+UmqKrtcC5sKegmpaTkpKVmZ6Xin90amNdWlpcYWhyfIiUoaOXjYN6dG9sa21xd3+Ik56jmI2De3RvbGtfUUQ5MCssMz1JVmRzgoN0"
    "ZVZHOS0kICQtOUdWZXSDeGlZSjw4LyorMTtHVWNygYx9bV1OPzAiFxUdKjhHV2Z2hpaip661vrisoJWLg3x2c3FydXqBfG5gU0c9NTI0OkRPXF"
    "RGOS0mJCkzP01banmImKe3x9bm6t3Rxruxp5+Yk4+GdmZWRjYnFwkMGio6SlppeYmZqbKkl4t/dGtjXVpaXGFpY1NDMyMTBA0dLT1NXWx0c3V4"
    "foWOmKOimI+HgX17enyAhYyVnqm0raOakouGg4KDhYqQjoF0aF1VTkpKTVNbZXF+i5mZjYF2bWVfXFtdYmlyfIeUmY2Bd21lX1xbXlpPRT47PE"
    "FJU19seoiIeWtdUEQ5MjAyOURQXWt5iH1uX1FERT46Oz9HUl5reIePgHFiU0U5LiYlKjRATlxreomZqLa8w7yvopWKf3VtZ2NhYmZsc3doWUo9"
    "MCciJS05RlVcT0Q7NTQ4P0lVY3B/jZyru8ra6eHUx7uvpJqRioR/fXZmV0c3JxgMDhsrOkpaanqJmamqnI6BdGheVU5KSk1TW2RURDUlFw0SHy"
    "4+Tl1tfYOEiI2Tm6SilouCeXJua2pscXd/iJOeqqGWjIR8d3Nyc3Z7gYZ4al1RRz86Oj5FT1tndYOSkIN2amBXUExLTlRcZnF9ipGDd2tgV1BM"
    "TE5UW1NOS0xPVl9qdoKQj4BzZlpQR0JAQkdQWmZzgI+DdWdbT1NNSkpOVV5odIGOlIZ3aVxPRDs2NThASlZjcYCOnay7y8O0ppmLf3NoX1hTUV"
    "NXXmZxZFRFNScaEhcjMUBQX1pRSUVER01VYGx5hpSiscDP3ubYy76xpJmOhHx1cG1saVpLPC4iGhskMT9OXWx8jJurpJWHeGteUkc/Ozo+RU9b"
    "WEk7LSIdHyk1Q1JhcICPlJecoamlmIuAdWxkXltaXWJpcnyHlKGWi4B2bmhkYmNmbHR9cWNVRzsxKyovOERRX259jIl6bWBUSUE8Oz9GT1pndI"
    "KJe21gVEpCPTw/Rk9aXVtbX2RsdoCMmJaJfHFmXVZRUFFWXWZxfImWi35xZVthXFpaXWNrdH+Ll5uNf3JmWlFKRUVHTlZhbXmHlaOywcy9rp+R"
    "g3VoXVJKREFDSFBaZmJSQjIiEgMOHi49TV1nXlhVVFZbY2x2go+cqrjG1ePf0cO1p5qOgnduZmBdXF5fUUQ4LyorMTtHVGNxgI+frp+QgXJjVU"
    "c7MSsqLzhEUV5QRDkxLS41P0tZZ3WEk6Knq7CrnY+CdWlfVk9LS01TW2VxfYuYjIB0aWBZVFJTV15mcW1dTj8xJBwaIi48SlppeIiCdGVXST0z"
    "LSwwOURRX218g3RlV0o+NC0sMDlEUV9ra25zeoKMl6Kfk4d8c2tlYWBhZWtzfIeTlIuEfHJpaGpqam1yeIGLlaGilYh8cWdfWVVVV1xjbXeDkJ"
    "2quMfHuKmZinxtX1JGPDUyNDpET1xjU0M0JRcOEyEwP09ebm1nZGRmanB5go2ZpbK/zdvo2cq8rZ+RhHdsYVhRTUxPVFtPRT46Oj9HUV1qeIaV"
    "pKucjHxtXU4/MSUcGyIuPEpZWk9GQD0+Q0tWYm98ipmotrq0pZaHeWxfU0hAOzs+RU9aZ3WDkYR2aV1TSkVCQ0hQWmZqWko6KxwODBgnN0dWZn"
    "aGfm9fUEEzJx4cIi47Slhod35vX1BCNCceHCItO0lYaHd9goiQmKKtqZ6TiYB5dHFwcXR5gImTk4h+dm9qaFhbYGhxfIeOl6Gsq5+Th310bWhl"
    "ZGZrcXmDjpqms8DOxLSllYZ2Z1hKPC8mIiQtOUdVZFdIOi0jHiEqNkRTYnF8d3R0dXl/ho+ZpK+7yNXj5NTFtqeYinxuYVVLQj08P0ZPWlNNSk"
    "pOVF1odICOnKqqmop6alpKOyscDgwYJzdGVmZcVE9NTlJZYmx4hZKgrry/r6CRgXJkVkg8MiwrMDhEUV9ufIt8bmBTRz01MjQ6RE9calpKOioa"
    "DAkXJzZGVmZ2hnxsXEw8LR4QDBcmNkVVZXV8bFxMPS0eEQwXJjVFVWV0hJGWnaavubSpn5aPiIOAgICDiI+WlIh8cWhgW1hITFJbZXF+i5motr"
    "WpnpSKgnx3dXR2eoCHkJqksLzJ0sKyopKCc2NTRDUmGRIXIzFAUGBeUEQ5MS4wNkBMWmh2hYaEhIWIjZScpa+6xtHa4+DQwbGik4R1ZlhLPzQu"
    "LDA5RFFeXFpaXWNqdH6Kl6SxqpqKempaSjoqGwwIFyY2RlZmamNeXV1hZ294g46bqLbDvKycjX1uXk9AMiYdGyIuO0pZaHiGd2hZSj0wJyIlLT"
    "lGVWNcTT4vIhgXHyw6SVloeId7a1tLOywcDAYVJTREVGR0e2tbTDwsHAwGFSQ0RFRkdISUpKyzvMXAtqyknZeTkI+Qk5edmYt+cWVbUkxIOD1F"
    "T1todoSTobDAtKqgmJGLh4WEhomOlZ2msLvH09HBsaGRgXFhUUEyIhICDh4uPk5eZlpPRkA9P0RMV2NwfYuWlJSVmJyipqmutLvEzdfdzr6uno"
    "9/cGBRQjQoHx0iLTtJWGdpamxxeICKlaGtuqubi3xsXE0+LyIYFx8sOklYaHdybmxtcHV8hY6ZpbG+yrqqmot7a1tLOywdDwwYJzZGVmV1g3Nk"
    "VEU1JxoSFyMxQE9fYVNFOC4nJyw2QlBebXyLfW1dTj8wIhcVHSo4R1dmdn1tXk4/MCIXFR0pOEdWZnaFlaW1wcHBw8O6sqymo6CfoKOmoZOEdm"
    "hbT0U9OCkuOEVSYG9+jZ2svMC3rqafmpeVlJaZnaOqs7i9w8nRwbKikoJyYlNDNCQXDhQhMEBPXVxeXFVQTU9TWmNteYaToaOdmJWUlJaan6au"
    "t8DL1sy8rJyMfW1dTT0uHxENFyY1RFRaYGhxfIaOl6Grt72uno9/cGFTRTguJyYsNUJPXmx7gX58fYCEipKbpbC7yMq6qpqKempaSzsrGwwHFi"
    "Y1RVVldYJyYlJCMiISAw4eLj1NXWhbT0Q8NzY6QkxYZXOBioBxYlRGOS4mJSozQE1canqAcWJURjktJiQpMz9NW2p5iZiotLKxsbO3u8G7trKw"
    "r7CyrJ2Nfm9gUkU4LikZIi49TFtqeoqZqbnJxLy0rqqmpKSlp6SjpKaprrS7xMO0pJSFdWZXSDotIx4hKzdFUk5NT1RcX11eYmhweYSQnJ2Vjo"
    "mGhISHi5GYoKq0wMzMvKycjHxsXEw8LB0NBRQkNENHS1JbZXF+jJqot8LBsqOUhXdpW09EPDc2OkJMWGVzgZCOjI2Pk5mgqLG7xtLLu6ucjHxs"
    "XU0+MCIYFh4rOUhYZ3eDc2NTQzQlFw4TIS8/T15uZVtRSkdGSVBYY297g3t2cmlcT0Q7NjQ4QEpWY3F/hndpXE9EOzU0OD9KVmNxf46dqKSioa"
    "Gkp6yzusPCwL/AuamZinpqW0w9LiIZCxkpOEhYaHiImKi3x9HKw725sqminJiVk5SWmp+mrrbAtqiYiXpsXlBEOTEuMDdBS0M+PUBGT1pnbnF2"
    "fYaQm5mPh396dnR1d3yCipSeqbXCzb2tnY19bl5PPzAiFxQcKDc3ODxET1todoSTorHAxrepmox/cmVbUUpGRklPWGNue4mXnZydn6Korra+yN"
    "Ldzb6un4+AcWJTRTguJyYrNUFOXWx7d3VmV0g6LSMeISo2RFNicXFnX1pWVlleZW95f3VtZ2NhYlpRSkVER01WYGx5h41/cmZaUUlFREdNVmBs"
    "eYaUn5mVkpGSlJiepa22wMvPx7eomIh4aFhIOCkZCw==";
static GLuint g_noiseTex, g_sampRep; static double g_t0 = -1.0;
// v2.5.0: cache da cupula de nuvens (hemisferio de cima em projecao estereografica; RGBA8 pre-multiplicado) + frequencia dos passes de aprendizado
static const int CLOUD_TEX = 1024;         // v2.6.1: 512 -> 1024 (nuvens ~2x mais nitidas). O culling por ladrilhos paga o custo (so o que a camera ve e' refeito)
static const int CLOUD_TS = 8, CLOUD_NT = CLOUD_TS * CLOUD_TS;   // v2.6.1: cache em 8x8 ladrilhos de 128x128 (shader: uCloudAge[64])
static const int FR_CLOUD_CULL = 1;        // 1 = so redesenha ladrilhos do cache que o jogador pode ver (campo de visao + espelho); 0 = todos em rodizio
static_assert(CLOUD_NT == 64, "uCloudAge[64] no shader");
static float g_tileT[CLOUD_NT]; static bool g_tileOK[CLOUD_NT];   // instante (s) do ultimo desenho de cada ladrilho / ja foi desenhado
static GLuint g_cloudProg = 0, g_cloudTex = 0, g_cloudFbo = 0; static Locs LC; static bool g_cloudOK = false; static bool g_cloudDirty = true;
// v2.8.1: cache em DOIS buffers. g_cloudTex = FRENTE (lida pelo passe principal); g_cloudTex2/g_cloudFbo2 = TRAS (onde a geracao nova e' desenhada).
// Todos os ladrilhos de uma geracao usam o MESMO tempo (g_genT), entao nao ha emenda entre ladrilhos; quando a geracao termina, os buffers trocam.
static GLuint g_cloudTex2 = 0, g_cloudFbo2 = 0, g_cloudTexO = 0, g_cloudFboO = 0;   // v2.8.2: + buffer ANTERIOR (O)
static float g_swapT = -1.0e9f, g_swapPeriod = 0.6f;   // v2.8.2: instante da ultima troca e duracao do intervalo anterior (rampa da mistura)
static float g_genT = 0.0f, g_genStart = -1.0e9f; static bool g_genDone[CLOUD_NT];
static GLuint g_skyFillProg = 0, g_skyFillTex = 0, g_skyFillFbo = 0; static GLint g_skyFillLoc = -1; static bool g_skyFillOK = false;   // v2.6.1
// v2.7.0: reflexo em resolucao reduzida. g_rtState: 0 = nao testado, 1 = ok, -1 = falhou (volta pro caminho de resolucao cheia)
static GLuint g_compProg = 0, g_rtTex = 0, g_rtFbo = 0; static Locs LK; static GLint g_rtW = 0, g_rtH = 0, g_rtFmt = 0; static int g_rtState = 0;
// v2.8.0: sol/nuvens por dimensao. g_ev* = passe de evidencia 2x1 (RGBA8) lido por PBO; g_dim* = maquina de estados na CPU.
static GLuint g_evProg = 0, g_evTex = 0, g_evFbo = 0, g_evPbo = 0; static Locs LE; static bool g_evOK = false;
enum { DS_ASSUMED = 0, DS_OVERWORLD = 1, DS_OTHER = 2 };
static int    g_dimState = DS_ASSUMED;     // assumido Overworld | Overworld confirmado | Nether/End
static int    g_dimMem = 0;                // memoria da ultima dimensao: 0 nenhuma | 1 Overworld (assumido/confirmado) | 2 Nether/End
static float  g_dimVis = 1.0f;             // 0..1: visibilidade do sol e das nuvens (vai pro shader em uDim.x)
static bool   g_dimEnd = false;            // v2.9.0: o estado Nether/End atual veio de evidencia de End (vazio abaixo do horizonte)
static float  g_endVis = 0.0f;             // v2.9.0: 0..1 fade do buraco negro (vai pro shader em uDim.z)
static float  g_spaceVis = 0.0f;           // v2.10.0: 0..1 fade do skybox de espaco / estrelas cadentes (End)
static float  g_dimFadeIn = 3.5f;          // duracao (s) do fade-in
static double g_lastSceneT = -1.0, g_dimLastT = -1.0;
static bool   g_gapHandled = false, g_sunCatchUp = false;
static int    g_brightN = 0, g_voidN = 0, g_netherN = 0, g_dayContraN = 0;   // contadores de evidencia
static int    g_evTick = 0, g_evIssued = -1000, g_evLogN = 0; static bool g_evPending = false;
static GLuint g_rnProg = 0, g_rnTex = 0, g_rnFbo = 0, g_rnPbo = 0; static Locs LR; static GLint g_rnSeedLoc = -1; static bool g_rnOK = false, g_rnPending = false; static int g_rnIssued = -1000, g_rnLogN = 0;   // v2.11.1: evidencia de chuva
static float  g_rainScore = 0.0f, g_rainVis = 0.0f; static bool g_rainOn = false;                          // v2.11.1: placar, fade 0..1 e estado ligado/desligado da chuva
static const int RN_W = 24, RN_H = 12;
static GLuint g_grTex = 0, g_grFbo = 0; static int g_grW = 0, g_grH = 0; static bool g_grFail = false;   // v2.12.0: alvo dos god rays
static GLuint g_spProg = 0, g_spTex = 0, g_spFbo = 0; static int g_spBand = 0; static bool g_spBaked = false, g_spFail = false;   // v2.11.2: nebulosa assada
static float  g_skyFrac = 0.5f;   // v2.11.2: fracao de amostras de ceu na tela (evidencia de dimensao); 0 = sem ceu visivel, 1 = so ceu
static const double FR_DIM_MEM_SEC = 300.0;   // memoria da dimensao anterior vale por ~5 min
static const int    FR_EV_EVERY    = 6;       // passe de evidencia a cada N quadros
static const int FR_LEARN_EVERY = 2;   // ceu (LUT) e probe aprendem a cada N quadros, com peso x N (mesma velocidade em tempo real)
static_assert(FR_LEARN_EVERY == 2, "v2.7.0: o aprendizado alterna ceu (quadros pares) / probe (impares); com outro valor ajuste reflectInner");
static const int FR_SUN_EVERY   = 4;   // rastreador do sol a cada N quadros
static int g_learnTick = 0, g_sunTick = 0;
static bool b64decode(const char* in, unsigned char* out, size_t outN) {
    static int T[256]; static bool init = false;
    if (!init) { for (int i = 0; i < 256; i++) T[i] = -1; const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; for (int i = 0; i < 64; i++) T[(unsigned char)A[i]] = i; init = true; }
    size_t o = 0; int acc = 0, bits = 0;
    for (const char* q = in; *q; q++) {
        int v = T[(unsigned char)*q]; if (v < 0) continue;
        acc = (acc << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; if (o < outN) out[o++] = (unsigned char)((acc >> bits) & 0xFF); }
    }
    return o == outN;
}
// mesmo cabecalho com o probe ligado (se o shader principal falhar com isso, recompila sem)
static const char* kHdrProbe = R"GLSL(#version 300 es
precision highp float;
precision highp int;
#define FR_PROBE 1
vec3 frSanB(vec3 c, vec3 fb) { return (any(isnan(c)) || any(isinf(c))) ? fb : clamp(c, 0.0, 64.0); }
float frSanA(float a) { return (isnan(a) || isinf(a)) ? 0.0 : clamp(a, 0.0, 1.0); }
)GLSL";

// código comum aos dois shaders: reconstrução de posição/normal e estimativa do "pra cima" do mundo
static const char* kCommon = R"GLSL(
uniform highp sampler2D uDepth;
uniform vec2 uSize; uniform vec2 uP; uniform vec2 uAB;
vec3 viewPos(ivec2 px){
  float d = texelFetch(uDepth, px, 0).r;
  float zv = -uAB.y / (d*2.0 - 1.0 + uAB.x);
  vec2 ndc = (vec2(px) + 0.5) / uSize * 2.0 - 1.0;
  return vec3(ndc.x * (-zv) / uP.x, ndc.y * (-zv) / uP.y, zv);
}
vec3 normalAtR(ivec2 px, int r){
  ivec2 ex = ivec2(r, 0), ey = ivec2(0, r);
  vec3 P = viewPos(px), Pr = viewPos(px+ex), Pl = viewPos(px-ex);
  vec3 Pu = viewPos(px+ey), Pd = viewPos(px-ey);
  vec3 dx = abs(Pr.z-P.z) < abs(P.z-Pl.z) ? Pr-P : P-Pl;
  vec3 dy = abs(Pu.z-P.z) < abs(P.z-Pd.z) ? Pu-P : P-Pd;
  return normalize(cross(dx, dy));
}
vec3 normalAt(ivec2 px){ return normalAtR(px, 1); }
// superfície mais comum numa grade 8x6 sobre a tela toda = chão. Retorna quantas amostras concordam (0 = falhou).
float estimateUp(out vec3 up, vec3 prior){
  vec3 ns[48]; float okf[48];
  for (int k = 0; k < 48; k++) {
    float fx = (float(k % 8) + 0.5) / 8.0;
    float fy = (float(k / 8) + 0.5) / 6.0;
    ivec2 px = ivec2(vec2(fx, fy) * uSize);
    float d = texelFetch(uDepth, px, 0).r;
    vec3 n = normalAt(px);
    ns[k] = n;
    okf[k] = (d < 0.9999 && abs(n.x) < 0.2 && n.y > -0.05) ? 1.0 : 0.0;
  }
  // v2.0.2: olhando RETO, paredes/morros de frente (normal ~ (0,0,1)) tambem passam no filtro acima e podiam formar o maior grupo,
  // fazendo o "pra cima" estimado virar 90 graus e o chao ser descartado. Agora o grupo que concorda com o "pra cima" anterior ganha bonus.
  int bestI = -1; int bestC = 0; float bestS = 0.0;
  for (int i = 0; i < 48; i++) {
    if (okf[i] < 0.5) continue;
    int c = 0;
    for (int j = 0; j < 48; j++) { if (okf[j] > 0.5 && dot(ns[i], ns[j]) > 0.95) c++; }
    float sc = float(c) + (dot(ns[i], prior) > 0.9 ? 6.0 : 0.0);
    if (sc > bestS) { bestS = sc; bestC = c; bestI = i; }
  }
  up = vec3(0.0, 1.0, 0.0);
  if (bestI >= 0 && bestC >= 3) {
    vec3 acc = vec3(0.0);
    for (int j = 0; j < 48; j++) { if (okf[j] > 0.5 && dot(ns[bestI], ns[j]) > 0.95) acc += ns[j]; }
    if (length(acc.yz) > 1e-3) { up = normalize(vec3(0.0, acc.y, acc.z)); return float(bestC); }
  }
  return 0.0;
}
// "pra cima" do mundo no espaço da câmera, guardado de um frame pro outro (textura 1x1: R=up.y, G=up.z)
uniform highp sampler2D uUpTex;
vec3 getUp(){
  vec4 v = texelFetch(uUpTex, ivec2(0, 0), 0);
  return normalize(vec3(0.0, v.r * 2.0 - 1.0, v.g * 2.0 - 1.0));
}
// v2.0.1: confianca (0..1) de que a matriz de view capturada esta certa (canal B do estado). Sobe devagar quando matriz e chao concordam
// COM evidencia forte e desce quando discordam; nao oscila com o movimento da camera. Quando alta, o "pra cima" passa a vir da matriz
// (sem atraso), e os portoes (probe/nuvens) usam a confianca em vez da concordancia instantanea (que caia ao girar e as nuvens piscavam).
float getTrust(){ return texelFetch(uUpTex, ivec2(0, 0), 0).b; }
// v2.3.0: camera submersa (0..1, canal A do estado, com histerese). > 0.5 = debaixo d'agua: o passe todo fica desligado.
float getSub(){ return texelFetch(uUpTex, ivec2(0, 0), 0).a; }
float viewGate(vec3 matUp, vec3 up){
  return max(smoothstep(0.93, 0.985, dot(matUp, up)), smoothstep(0.3, 0.7, getTrust()));
}
)GLSL";

static const char* kVS = R"GLSL(
// v2.5.0: tudo que e' CONSTANTE no quadro (sol, fade, portao da matriz, camera submersa) e' calculado aqui, 3x por quadro, e passado como "flat".
// Antes o fragment shader refazia isso por pixel (cos/sin, leituras de textura) no ceu inteiro e em todo pixel de chao que refletia o ceu.
uniform highp sampler2D uSky;
uniform mat3 uR;
uniform vec4 uSun;    // x = brilho (0 desliga)  y = raio do sprite (tan)  z = azimute (rad)  w = elevacao (rad)
uniform vec4 uSun2;   // x = reflexo na agua  y = reflexo no chao  z = some de noite (1 liga)  w = 1 se segue o jogo
uniform highp sampler2D uSunTex;
uniform float uSunAxis;
uniform vec4 uDim;     // v2.8.0: x = visibilidade do sol/nuvens por dimensao (0..1)  v2.9.0: z = fade do buraco negro (End)
uniform vec4 uBH;      // v2.9.0: x = brilho (0 desliga)  y = raio (tan)  z = azimute (rad)  w = elevacao (rad)
uniform vec4 uRainU;   // v2.11.0: x = forca (0 desliga)  y = modo (1 auto | 2 sempre)  z = chuva detectada 0..1 (v2.11.1)
flat out float vRain;  // v2.11.0: chuva 0..1*forca
out vec2 vUV;
flat out vec3 vUp;
flat out float vSub;    // camera submersa (0..1)
flat out float vGate;   // portao da matriz de view (0..1)
flat out vec3 vSunD;    // direcao do sol no mundo
flat out float vDim;   // v2.8.0
flat out float vTime;   // v2.8.8: tempo (s, mod 3600) p/ as faiscas do sol na agua
flat out vec3 vBHD;     // v2.9.0: direcao do buraco negro no mundo
flat out vec4 vBHK;     // v2.9.0: x = brilho*fade  y = cos minimo do disco  z = fade (oclusao)  w = 1 no passe SO do buraco negro (resolucao cheia)
flat out vec4 vSunK;    // x = fade dia/noite  y = sol visivel (0/1)  z = cos minimo do disco (ceu/agua)  w = cos minimo do brilho no chao
void main(){
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  vUV = p;
  vDim = uDim.x;
  vTime = uDim.y;
  gl_Position = vec4(p*2.0-1.0, 0.0, 1.0);
  vec3 upv = getUp();
  vUp = upv;
  vSub = getSub();
  vGate = viewGate(uR * vec3(0.0, 1.0, 0.0), upv);
  float ce = cos(uSun.w);
  vec3 S = vec3(sin(uSun.z) * ce, sin(uSun.w), cos(uSun.z) * ce);
  if (uSun2.w > 0.5) {
    vec4 st = texelFetch(uSunTex, ivec2(0, 0), 0);
    if (st.g > 0.3) {                                        // rastreador travou no sol do jogo
      float c = cos(st.r), sn = sin(st.r), cp = cos(uSunAxis), sp = sin(uSunAxis);
      S = vec3(c * cp, sn, -c * sp);                         // Ry(phi) * (cos, sin, 0)
    }
  }
  float fade = smoothstep(-0.10, 0.03, S.y);                 // abaixo do horizonte = noite: sem sol
  if (uSun2.z > 0.5) {
    // v2.8.0: media (so dos bins APRENDIDOS) em vez do bin do zenite sozinho: ele so atualiza olhando reto pra cima e ficava com o azul velho do Overworld (sol no End)
    float sl = 0.0, sw = 0.0;
    for (int i = 0; i < 64; i++) {
      vec4 t = texelFetch(uSky, ivec2(i, 0), 0);
      float wgt = step(0.3, t.a);
      sl += wgt * dot(t.rgb, vec3(0.2125, 0.7154, 0.0721)); sw += wgt;
    }
    fade *= smoothstep(0.18, 0.40, sw > 0.5 ? sl / sw : 0.0);
  }
  fade *= uDim.x;                                            // v2.8.0: dimensao (End/Nether = 0)
  float seen = 1.0;                                          // 0 se o centro do sol cai num pixel que NAO e ceu; 1 se visivel ou fora da tela
  vec3 sv = uR * S;
  if (sv.z <= -0.05) {
    vec2 suv = vec2(sv.x * uP.x, sv.y * uP.y) / (-sv.z) * 0.5 + 0.5;
    if (suv.x >= 0.02 && suv.x <= 0.98 && suv.y >= 0.02 && suv.y <= 0.98) {
      seen = textureLod(uDepth, suv, 0.0).r > 0.9999 ? 1.0 : 0.0;
    }
  }
  float r1 = max(uSun.y, 1e-4);
  float r2 = max(uSun.y * 2.4, 1e-4);
  vSunD = S;
  vSunK = vec4(fade, seen, max(inversesqrt(1.0 + r1 * r1), 0.05), max(inversesqrt(1.0 + r2 * r2), 0.05));
  float bce = cos(uBH.w);
  vBHD = vec3(sin(uBH.z) * bce, sin(uBH.w), cos(uBH.z) * bce);
  float rb = max(uBH.y, 1e-4);
  vBHK = vec4(uDim.z * uBH.x, max(inversesqrt(1.0 + rb * rb), 0.05), uDim.z, uDim.w);
  float rn = 0.0;                                            // v2.11.0/2.11.1: chuva (modo 1 = detectada pelos tracos na tela, uRainU.z; modo 2 = sempre)
  if (uRainU.x > 0.0 && uDim.w > 2.5) {
    rn = uRainU.y > 1.5 ? 1.0 : uRainU.z;
    rn *= uRainU.x * uDim.x;                                 // Nether/End (uDim.x = 0): sem chuva
  }
  vRain = rn;
}
)GLSL";

static const char* kSpaceFns = R"GLSL(
float spH(vec3 p){ p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }   // hash sem sin() (barato no Mali)
float spN(vec3 p){
  vec3 i = floor(p); vec3 f = fract(p); f = f * f * (3.0 - 2.0 * f);
  float a = spH(i);                    float b = spH(i + vec3(1.0, 0.0, 0.0));
  float c = spH(i + vec3(0.0, 1.0, 0.0)); float e = spH(i + vec3(1.0, 1.0, 0.0));
  float g = spH(i + vec3(0.0, 0.0, 1.0)); float h = spH(i + vec3(1.0, 0.0, 1.0));
  float k = spH(i + vec3(0.0, 1.0, 1.0)); float m = spH(i + vec3(1.0, 1.0, 1.0));
  return mix(mix(mix(a, b, f.x), mix(c, e, f.x), f.y), mix(mix(g, h, f.x), mix(k, m, f.x), f.y), f.z);
}
// nebulosa: roxo profundo -> magenta, azul onde n2 alto, vermelho escuro onde n2 baixo, nucleos rosados. Escura de proposito (luminancia media ~0.06: nao engana a deteccao de dimensao).
vec3 spaceSky(vec3 d, float tm){
  float w = tm * (6.2831853 / 3600.0) * 6.0;                       // periodo de 10 min (vTime e' mod 3600: sem salto)
  vec3 q = d * 2.1 + 0.10 * vec3(sin(w), 0.0, cos(w));
  float n1 = 0.0; float amp = 0.5; vec3 pp = q;
  for (int i = 0; i < 4; i++) { n1 += amp * spN(pp); pp = pp * 2.03 + 1.7; amp *= 0.5; }
  float n2 = spN(d * 1.3 + 11.0);
  float n3 = spN(d * 3.4 + 5.0);
  float dens = smoothstep(0.34, 0.86, n1);
  float core = smoothstep(0.60, 0.95, n1 * (0.75 + 0.5 * n3));
  vec3 hue = mix(vec3(0.20, 0.04, 0.42), vec3(0.70, 0.14, 0.80), smoothstep(0.25, 0.75, n2));
  hue = mix(hue, vec3(0.08, 0.16, 0.72), smoothstep(0.62, 0.88, n2) * 0.85);
  hue = mix(hue, vec3(0.60, 0.10, 0.22), smoothstep(0.30, 0.10, n2) * 0.8);
  float lane = 1.0 - 0.45 * smoothstep(0.55, 0.80, spN(d * 5.2 + 3.0)) * dens;   // poeira escura dentro da nuvem
  return vec3(0.004, 0.003, 0.016) + (hue * dens * 0.42 + vec3(1.0, 0.55, 0.95) * core * 0.28) * lane;
}
)GLSL";

static const char* kFS = R"GLSL(
uniform sampler2D uColor;
uniform highp sampler2D uSky;     // LUT 64x1: cor do céu por elevação (aprendida dos pixels de céu vistos na tela)
uniform highp sampler2D uSkyFill; // v2.6.1: LUT 64x1 "preenchida": em cada bin, o bin aprendido mais proximo (alpha 0 = nenhum aprendido)
uniform vec4 uParams;   // x=strength y=stepLen z=thickness w=floorCos
uniform vec3 uParams2;  // x=steps y=tint z=debugMode
uniform vec3 uParams3;  // x=F0 y=forca do reflexo do ceu z=raio (px) do teste de planaridade (0=desliga)
uniform vec3 uRT;       // v2.7.0: x = 1 se o destino e' o alvo de resolucao reduzida (saida pre-multiplicada: rgb = cor*opacidade, a = opacidade)  yz = tamanho do alvo (px)
uniform float uMaxDist; // v2.7.0: distancia maxima do reflexo (blocos; 0 = sem limite)
in vec2 vUV;
flat in vec3 vUp;
flat in float vSub;
flat in float vGate;
flat in vec3 vSunD;
flat in float vDim;
flat in vec4 vSunK;
flat in vec3 vBHD;
flat in vec4 vBHK;
flat in float vRain;   // v2.11.0
flat in float vTime;
out vec4 oColor;
float viewZ(vec2 uv){
  float d = textureLod(uDepth, uv, 0.0).r;
  return -uAB.y / (d*2.0 - 1.0 + uAB.x);
}
#ifdef FR_PROBE
uniform sampler2D uProbe;   // 512x128: memoria do ambiente por DIRECAO do mundo (azimute x elevacao 0..90), aprendida dos pixels acima do horizonte
uniform mat3 uR;            // rotacao mundo->view da camera (capturada das matrizes que o jogo envia)
uniform vec2 uProbeOn;      // x = 1 se probe+matriz ok   y = peso (0..1)
#endif
// v2.0.0: NUVENS POR PARALLAX OCCLUSION MAPPING (POM). Antes: N camadas de fbm empilhadas (1 fbm por camada). Agora: UM heightfield 2D
// (o fbm voronoi = espessura da nuvem, pendurada no teto: a nuvem ocupa t >= 1-H) e um ray-march curto por ele, com deslocamento de
// paralaxe (uv = p0*(1+k*t)). O primeiro ponto onde o raio entra na nuvem e' a BARRIGA visivel (refinada por interpolacao linear
// entre os dois passos); a cor vem da espessura (borda fina = clara, miolo grosso = escuro) + auto-sombra de 1 amostra rumo a uma
// "luz" fixa no espaco da nuvem. Jitter por pixel esconde o degrau. Passos = antigo "camadas".
uniform vec4 uCloudA;             // x = 0 desliga as nuvens (o resto so e' usado pelo passe que enche o cache)
uniform vec4 uCloudB;             // z = opacidade das nuvens no ceu visivel
uniform highp sampler2D uCloudTexO;  // v2.8.2: geracao ANTERIOR do cache (mistura suave com a atual)
uniform float uCloudMix;               // v2.8.2: 0 = so a anterior, 1 = so a atual
uniform highp sampler2D uCloudTex;   // v2.5.0: CACHE da cupula de nuvens 256x256 (projecao estereografica do hemisferio de cima), RGBA8 pre-multiplicado: rgb = cor*alpha*0.5, a = alpha
uniform vec4 uWater;              // v2.2.0: x = intensidade do reflexo (0 desliga)  y = transparencia (0..1)  z = opacidade estimada do azul da agua (0..0.9)  w = Fresnel da agua (0 = forte, mostra nuvens | 1 = so rasante)
// v2.1.1: a agua do Minecraft e' translucida e NAO entra na profundidade (so o fundo dela), entao o teste de chao/ray-march nunca
// via a superficie e o estilo da v2.1.0 nao pegava. Agora a agua e' achada pela COR (azul dominante) e refletida so com a direcao do raio
// (ceu + nuvens), sem precisar de profundidade: normal plana (sem ondas) e Fresnel de Schlick com rugosidade (F0 0.0023, max 0.696).
float waterness(vec3 c){ return smoothstep(0.06, 0.20, c.b - c.r) * smoothstep(-0.06, 0.0, c.b - c.g); }
// v2.8.3: MASCARA DE AGUA MAIS ESTAVEL. A agua e' achada pela cor, e em rasos claros (areia), agua esverdeada (pantano) ou fundo com textura, o pixel
// falha no teste sozinho: o reflexo aparecia so em retalhos (bordas retas, "cortado ao meio"). Pixel que NAO e' terroso (azul >= vermelho) ganha o status de agua
// se a media de 8 amostras vizinhas (raios 8 e 24 px, ignorando ceu) for agua. So roda nos pixels que falharam no teste direto.
float waterAvg(ivec2 px){
  const ivec2 o[8] = ivec2[8](ivec2(8, 0), ivec2(-8, 0), ivec2(0, 8), ivec2(0, -8), ivec2(24, 24), ivec2(-24, 24), ivec2(24, -24), ivec2(-24, -24));
  ivec2 mx = ivec2(uSize) - ivec2(1);
  float acc = 0.0;
  for (int i = 0; i < 8; i++) {
    ivec2 q = clamp(px + o[i], ivec2(0), mx);
    if (texelFetch(uDepth, q, 0).r < 0.9999) acc += waterness(texelFetch(uColor, q, 0).rgb);
  }
  return acc * 0.125;
}
// v2.5.0: nuvens = 1 leitura do cache (antes: hash/POM por pixel). dirW = direcao UNITARIA no mundo com y > 0. Cor final = fundo*(1-a*m) + rgb*m.
// v2.7.1: so POM (o estilo em blocos e a compensacao de vento por idade da faixa foram removidos).
vec4 cloudAt(vec3 dirW){
  vec2 uv = dirW.xz * (0.5 / (1.0 + dirW.y)) + 0.5;
  vec4 t = mix(textureLod(uCloudTexO, uv, 0.0), textureLod(uCloudTex, uv, 0.0), uCloudMix);   // v2.8.2: 2 leituras, movimento continuo entre geracoes
  return vec4(t.rgb * 2.0, t.a);
}
// v2.5.0: asin(x)/(pi/2) para x em 0..1 (Abramowitz-Stegun 4.4.45, erro < 3e-5) e atan2 (erro < 1e-4 rad): bem mais baratos que os da GPU
float asinN(float x){
  x = clamp(x, 0.0, 1.0);
  return 1.0 - sqrt(1.0 - x) * (0.99995696 + x * (-0.13503823 + x * (0.04727743 - 0.01192305 * x)));
}
float atan2f(float y, float x){
  float ax = abs(x), ay = abs(y);
  float a = min(ax, ay) / max(max(ax, ay), 1e-8);
  float s = a * a;
  float r = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * a + a;
  if (ay > ax) r = 1.57079637 - r;
  if (x < 0.0) r = 3.14159274 - r;
  return y < 0.0 ? -r : r;
}

// v2.3.0 SOL PROPRIO: sprite radial (perfil extraido da imagem do sol: centro branco, anel amarelo, borda suave) desenhado no ceu visivel,
// refletido na agua (espelho exato, sem ondas) e no chao (brilho largo e fraco). Direcao fixa no MUNDO (azimute/elevacao do menu) ou seguindo o jogo.
// v2.5.0: a direcao (vSunD), o fade e o "visivel" vem do VS. O sprite e' radial: rho = tan(angulo ao sol) / raio, e |q|^2 = (|d|^2 - c^2) / c^2 (c = d.S, S unitario),
// entao nao precisa mais da base do plano tangente (cross/normalize). cosMin = 1/sqrt(1+raio^2): fora do disco o custo e' 1 produto escalar + 1 comparacao.
uniform vec4 uSun;    // x = brilho (0 desliga)  y = raio do sprite (tan)  z = azimute (rad)  w = elevacao (rad)
uniform vec4 uSun2;   // x = reflexo na agua  y = reflexo no chao  z = some de noite (1 liga)  w = 1 se segue o jogo
uniform vec4 uBH;     // v2.9.0
uniform vec4 uEnd;    // v2.10.0: x = reflexo do buraco negro (0..1)  y = skybox (forca*fade)  z = estrelas cadentes ativas (>0.5)  w = brilho das cadentes*fade
uniform vec4 uGodU;   // v2.12.0: x = forca  y = passos  z = alcance (fracao do caminho ate o sol)  w = decaimento por passo
uniform highp sampler2D uGodTex;   // v2.12.0: alvo dos god rays (baixa resolucao)
uniform vec4 uStarA[10];   // v2.10.0: xyz = cabeca (mundo)  w = cos minimo do alcance (2 = estrela apagada)
uniform vec4 uStarB[10];   // xyz = S (inicio do arco)  w = angulo da cabeca no arco (rad)
uniform vec4 uStarC[10];   // xyz = T (direcao do arco)  w = comprimento da cauda (rad)
uniform vec4 uStarD[10];   // xyz = S x T (normal do plano do arco)  w = fade da vida
#ifdef FR_PROBE
const vec4 SUN_LUT[32] = vec4[32](vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.996,0.996,0.996,1.0), vec4(0.995,0.995,0.989,1.0), vec4(0.994,0.995,0.974,1.0), vec4(0.996,0.994,0.957,1.0), vec4(0.995,0.994,0.930,1.0), vec4(0.995,0.993,0.897,1.0), vec4(0.995,0.992,0.854,1.0), vec4(0.996,0.987,0.803,1.0), vec4(0.997,0.978,0.792,1.0), vec4(0.997,0.973,0.798,1.0), vec4(0.997,0.970,0.814,1.0), vec4(0.997,0.971,0.834,0.77), vec4(0.997,0.972,0.852,0.10), vec4(0.997,0.972,0.854,0.0));
// rgb+alpha do sprite na direcao dirW (mundo). rs = escala do raio (chao = maior). soft > 0 amacia a borda (superficie fosca).
vec4 sunSprite(vec3 dirW, float rs, float cosMin, float soft){
  float c = dot(dirW, vSunD);
  if (c < cosMin) return vec4(0.0);
  float rho = sqrt(max(dot(dirW, dirW) - c * c, 0.0)) / (c * max(uSun.y * rs, 1e-4));
  if (rho >= 1.0) return vec4(0.0);
  float f = rho * 31.0; int i0 = int(f); int i1 = min(i0 + 1, 31);
  vec4 sp = mix(SUN_LUT[i0], SUN_LUT[i1], f - float(i0));
  sp.a *= mix(1.0, 1.0 - smoothstep(0.0, 1.0, rho), soft);
  return sp;
}
// v2.8.8 CHAO: brilho do sol REDONDO e macio (sem aro). Rw = direcao do espelho do plano (mundo, unitaria). Retorna 0..1 (nucleo 1, borda 0, suave).
float sunGlow(vec3 Rw, float cosMin){
  float c = dot(Rw, vSunD);
  if (c < cosMin) return 0.0;
  float R = max(uSun.y * 2.4, 1e-4);
  float rho2 = (1.0 - c * c) / (c * c) / (R * R);   // (tan do angulo / raio)^2
  if (rho2 >= 1.0) return 0.0;
  float g = 1.0 - rho2;
  return g * g;
}
// v2.9.0 BURACO NEGRO (End). Porte do shader de tela cheia "Gargantua" (original: shivam/himansu, melhorado por antispiral/leon): sombra do horizonte,
// anel de fotons (+ anel n=2), disco turbulento, raios horizontais e franjas cromaticas. Aqui e um sprite no ceu: a direcao do mundo vira coordenadas no plano
// tangente a vBHD (gnomonico), o efeito some suavemente na borda do disco, e a saida e (emissao aditiva, oclusao): a sombra tapa o ceu, o brilho soma.
// Sem vinheta, sem grao e sem estrelas de fundo (o ceu do End ja tem as dele). Fora do disco o custo e 1 produto escalar + 1 comparacao.
highp float bhHash(highp vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float bhNoise(vec2 p){
  vec2 i = floor(p); vec2 f = fract(p);
  float a = bhHash(i); float b = bhHash(i + vec2(1.0, 0.0)); float c = bhHash(i + vec2(0.0, 1.0)); float d = bhHash(i + vec2(1.0, 1.0));
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(a, b, u.x) + (c - a) * u.y * (1.0 - u.x) + (d - b) * u.x * u.y;
}
float bhFbm(vec2 p){ float v = 0.0; float amp = 0.5; for (int i = 0; i < 4; i++) { v += amp * bhNoise(p); p *= 2.05; amp *= 0.5; } return v; }
float bhFbm2(vec2 p){ float v = 0.0; float amp = 0.5; for (int i = 0; i < 2; i++) { v += amp * bhNoise(p); p *= 2.05; amp *= 0.5; } return v; }
vec3 bhPhoton(float t){
  vec3 white  = vec3(1.7, 1.45, 2.1);     // v2.9.1: paleta ROXA (original: branco / dourado / laranja / marrom)
  vec3 gold   = vec3(1.55, 0.6, 2.05);
  vec3 orange = vec3(0.85, 0.2, 1.5);
  vec3 dark   = vec3(0.22, 0.04, 0.42);
  vec3 c = mix(white, gold, smoothstep(0.0, 0.35, t));
  c = mix(c, orange, smoothstep(0.3, 0.7, t));
  c = mix(c, dark, smoothstep(0.65, 1.0, t));
  return c;
}
vec3 bhTonemap(vec3 c){ c = c / (1.0 + c * 0.6); return pow(c, vec3(0.85)); }
// dirW = direcao do mundo (unitaria). Retorna rgb = emissao (ja com brilho/fade), a = oclusao (sombra do horizonte).
vec4 blackHole(vec3 dirW, bool cheap){   // cheap = sem fbm (reflexo)
  float cs = dot(dirW, vBHD);
  if (cs < vBHK.y) return vec4(0.0);
  vec3 ea = normalize(cross(vBHD, vec3(0.0, 1.0, 0.0)));
  vec3 eu = cross(ea, vBHD);
  float Rb = max(uBH.y, 1e-4);
  vec2 uv = vec2(dot(dirW, ea), dot(dirW, eu)) / cs / Rb * 0.62;      // r = 0.62 na borda do disco (mesma escala do shader original: sombra 0.19)
  float r = length(uv);
  float ef = 1.0 - smoothstep(0.40, 0.62, r);                         // borda macia: nada de corte seco
  if (ef <= 0.0) return vec4(0.0);
  float t = vTime * 0.22;
  float pxUV = (2.0 / (uP.y * uSize.y)) / Rb * 0.62;                  // tamanho de 1 pixel em unidades do shader original
    float ang = atan(uv.y, uv.x + 1e-6);

    float shadowR = 0.19;
    float photonR = shadowR * 1.04; 

    float lensStrength = 0.045 / max(r - shadowR * 0.4, 0.012);
    lensStrength *= smoothstep(1.0, 0.15, r);
    float bentAng = ang + lensStrength * 0.85;
    float bentR = r - lensStrength * 0.018;

    vec3 col = vec3(0.0);

    // horizon edge width 
    float edgeAA = max(1.4 * pxUV, 0.0015);
    float shadow = smoothstep(shadowR, shadowR - edgeAA, bentR);

    float asym = 0.5 + 0.5 * cos(bentAng - 3.14159265 * 0.35);
    float ringDist = abs(bentR - photonR);
    float ring = exp(-ringDist * ringDist / (0.0008 + 0.005 * (1.0 - asym)));
    vec3 ringCol = bhPhoton(1.0 - asym) * ring * mix(1.6, 5.5, asym);

    // faint n=2 photon ring - higher-order images crowd exponentially close
    // to the photon sphere, just outside the shadow edge
    float ring2Dist = abs(bentR - (photonR - 0.0065));
    float ring2 = exp(-ring2Dist * ring2Dist / 0.00016) * mix(0.12, 0.4, asym);
    vec3 ring2Col = bhPhoton(1.0 - asym) * ring2;

    float bandInner = photonR + 0.01;
    float bandOuter = photonR + 0.16;
    float bandMask = smoothstep(bandInner, bandInner + 0.015, bentR)
                    * smoothstep(bandOuter, bandOuter - 0.1, bentR);

    // so the equatorial disk's image opens from a thin band into a ring
    // Gargantua-style halo
    float wrapAmount = 1.0 - smoothstep(photonR + 0.02, bandOuter, bentR);
    float horizonMask = smoothstep(0.4, 0.0, abs(uv.y) * 2.6 / max(r, 0.001));
    bandMask *= mix(horizonMask, 1.0, wrapAmount);

    vec3 bandCol = vec3(0.0);
    if (bandMask > 0.002) {                                              // v2.9.1: o fbm so roda onde o disco existe
      vec2 flowUv = vec2(bentAng * 2.6 - t * 2.2, bentR * 12.0 - t * 0.6);
      float turb = 0.5; float fine = 0.5;
      if (!cheap) { turb = bhFbm(flowUv); fine = bhFbm(flowUv * 3.0 + turb); }   // v2.9.2: versao barata (reflexo) sem ruido
      float flowT = clamp((bentR - bandInner) / (bandOuter - bandInner), 0.0, 1.0);
      bandCol = bhPhoton(flowT) * (0.35 + 1.4 * turb) * (0.8 + 0.35 * fine);
      bandCol *= bandMask * mix(0.5, 2.2, asym);
    }

    col += bandCol;
    col += ringCol;
    col += ring2Col;
    col *= (1.0 - shadow);

    float tightGlow = exp(-16.0 * ringDist);
    float softHalo   = exp(-3.5 * ringDist);
    float outerGlow  = exp(-1.1 * ringDist) * 0.05;
    col += bhPhoton(0.05) * 0.35 * tightGlow * (1.0 - shadow);
    col += bhPhoton(0.3)  * 0.10 * softHalo  * (1.0 - shadow);
    col += bhPhoton(0.2)  * outerGlow * (1.0 - shadow);

    // chromatic fringing and lightingbsteenfh 
    // a lens
    float ringSpread = 0.0008 + 0.005 * (1.0 - asym);
    float ringDistR = abs(bentR - (photonR + 0.002));
    float ringDistB = abs(bentR - (photonR - 0.002));
    float fringeR = max(exp(-ringDistR * ringDistR / ringSpread) - ring, 0.0);
    float fringeB = max(exp(-ringDistB * ringDistB / ringSpread) - ring, 0.0);
    col += vec3(fringeR, 0.0, fringeB) * 1.2 * mix(1.6, 5.5, asym) * (1.0 - shadow);

    float rim = smoothstep(shadowR + 0.006, shadowR, bentR) * smoothstep(shadowR - 0.02, shadowR, bentR);
    col += bhPhoton(0.0) * rim * 1.4 * (1.0 - shadow);

    // wide horizontal light rays 
    float distFromAxis = abs(uv.y);
    float beamWidth = 0.11 + 0.02 * sin(uv.x * 6.0 + t * 1.5);
    float beamMask = smoothstep(beamWidth, 0.0, distFromAxis);

    float beamReach = exp(-0.55 * max(r - photonR, 0.0));
    float beamSideTint = mix(0.35, 1.0, asym);

    float beamNoise = 0.5;
    if (!cheap && beamMask > 0.002) beamNoise = bhFbm2(vec2(uv.x * 3.0 - t * 1.8, uv.y * 20.0));
    float beamMaskFinal = beamMask * beamReach * step(photonR, r) * (0.6 + 0.4 * beamNoise);

    vec3 beamCol = bhPhoton(0.15) * beamMaskFinal * beamSideTint * 2.2;
    col += beamCol * (1.0 - shadow);

    float haloWidth = beamWidth * 2.6;
    float beamHalo = smoothstep(haloWidth, 0.0, distFromAxis) * beamReach * step(photonR, r);
    col += bhPhoton(0.3) * beamHalo * 0.4 * beamSideTint * (1.0 - shadow);

    col = bhTonemap(col);

    col = mix(col, col * vec3(0.94, 0.94, 1.08), smoothstep(0.4, 0.0, dot(col, vec3(0.333))));
    col = mix(col, col * vec3(1.0, 0.96, 1.06), smoothstep(0.3, 0.9, dot(col, vec3(0.333))));

    col = max(col + (bhHash(gl_FragCoord.xy + fract(vTime)) - 0.5) * (2.0 / 255.0) * step(0.002, dot(col, vec3(1.0))), vec3(0.0));   // v2.9.1: dither
    col *= vBHK.x * ef * vGate;
    return vec4(col, clamp(shadow * ef * vBHK.z * vGate, 0.0, 1.0));
}

// v2.10.0 CEU ESPACIAL DO END. Tudo em funcao da DIRECAO DO MUNDO (d unitaria): nao treme com a camera e nao precisa de textura.
uniform highp sampler2D uSpaceTex;   // v2.11.2: nebulosa assada (equirretangular, 1024x512)
vec3 spaceNeb(vec3 d){ return textureLod(uSpaceTex, vec2(atan(d.x, d.z) * 0.15915494 + 0.5, asin(clamp(d.y, -1.0, 1.0)) * 0.31830989 + 0.5), 0.0).rgb; }
vec3 spaceStars(vec3 d, float tm){
  vec3 col = vec3(0.0);
  {   // estrelas finas (muitas, pequenas)
    vec3 p = d * 46.0; vec3 c = floor(p); vec3 f = p - c;
    float h = spH(c);
    if (h > 0.80) {
      vec3 o = vec3(spH(c + 7.1), spH(c + 13.7), spH(c + 23.3)) * 0.6 + 0.2;
      float s = smoothstep(0.10, 0.0, length(f - o));
      float b = (0.35 + 0.65 * fract(h * 37.0)) * (0.82 + 0.18 * sin(tm * (1.5 + 3.0 * fract(h * 53.0)) + h * 40.0));
      col += mix(vec3(0.75, 0.82, 1.0), vec3(1.0, 0.82, 1.0), fract(h * 91.0)) * s * s * b * 1.3;
    }
  }
  {   // estrelas brilhantes (poucas, com halo)
    vec3 p = d * 21.0; vec3 c = floor(p); vec3 f = p - c;
    float h = spH(c + 41.0);
    if (h > 0.92) {
      vec3 o = vec3(spH(c + 3.3), spH(c + 17.9), spH(c + 29.1)) * 0.5 + 0.25;
      float dd = length(f - o);
      float b = 0.8 + 0.2 * sin(tm * (1.0 + 2.0 * fract(h * 71.0)) + h * 60.0);
      col += mix(vec3(0.85, 0.9, 1.0), vec3(1.0, 0.75, 1.0), fract(h * 17.0)) * (exp(-dd * dd / 0.0016) * 1.6 + exp(-dd * dd / 0.02) * 0.22) * b;
    }
  }
  return col;
}
// estrelas cadentes: a CPU entrega o arco de cada uma (circulo maximo S->T) e a posicao da cabeca; aqui so desenha cabeca + cauda afunilada (roxo -> azul)
vec3 shootStars(vec3 d, float nAct){
  vec3 acc = vec3(0.0);
  for (int i = 0; i < 10; i++) {
    if (float(i) >= nAct) break;                                   // v2.11.2: so as estrelas ativas
    vec4 A = uStarA[i];
    if (dot(d, A.xyz) < A.w) continue;                             // fora do alcance (ou apagada): 1 dot + 1 comparacao
    vec4 B = uStarB[i]; vec4 C = uStarC[i]; vec4 D = uStarD[i];
    float x = dot(d, B.xyz); float y = dot(d, C.xyz); float z = dot(d, D.xyz);
    float behind = B.w - atan(y, x);                               // rad atras da cabeca (> 0 = na cauda)
    float L = max(C.w, 1e-3);
    float hd2 = behind * behind + z * z;
    float t = clamp(behind / L, 0.0, 1.0);
    float tailOn = step(0.0, behind) * step(behind, L);
    float wd = max(mix(0.0038, 0.0007, t), 0.0010);
    float core = exp(-(z * z) / (wd * wd));
    float tail = tailOn * core * pow(1.0 - t, 1.7);
    float head = exp(-hd2 / 0.000025) * 1.6 + exp(-hd2 / 0.000484) * 0.30;
    vec3 tc = mix(vec3(1.0, 0.62, 1.0), vec3(0.32, 0.22, 1.0), pow(t, 0.7));
    acc += (tc * tail * 1.5 + vec3(1.0, 0.92, 1.0) * head + tc * tailOn * exp(-(z * z) / 0.000144) * (1.0 - t) * 0.12) * D.w;
  }
  return acc;
}

// v2.11.0 RESPINGOS DE CHUVA (porte do nlRainSplash). gp = xz do mundo (aqui relativo a camera), t = tempo. Retorna aneis + ponto de impacto 0..1.
float nlSplashHash(vec2 p) {
  p = fract(p*vec2(0.1031, 0.1030));
  p += dot(p, p.yx + 33.33);
  return fract((p.x + p.y)*p.x);
}
float nlRainSplash(vec2 gp, float t, float nl) {
  float res = 0.0;
  for (int i = 0; i < 2; i++) {
    if (float(i) >= nl) break;   // v2.11.2: 1 camada de aneis ao longe
    float fi = float(i);
    vec2 p = gp*(2.0 + 1.1*fi) + 19.7*fi;
    vec2 id = mod(floor(p), 61.0);
    vec2 f = fract(p) - 0.5;
    float h = nlSplashHash(id);
    float x = t*(1.1 + 0.4*fi) + 5.3*h;
    float cyc = floor(x);
    float ph = x - cyc;
    vec2 seed = id + cyc*1.37;
    float on = step(0.4, nlSplashHash(seed + 11.7));
    vec2 c = (vec2(nlSplashHash(seed), nlSplashHash(seed + 3.1)) - 0.5)*0.5;
    float d = length(f - c);
    float r = ph*0.42;
    float fade = (1.0 - ph)*(1.0 - ph);
    float ring = smoothstep(0.05, 0.0, abs(d - r)) + 0.6*smoothstep(0.03, 0.0, abs(d - 0.6*r));
    float dotv = smoothstep(0.07, 0.0, d)*smoothstep(0.3, 0.0, ph);
    res += on*(ring*fade + dotv);
  }
  return min(res, 1.0);
}
// v2.8.12 AGUA (importado do skywaterreflection2, sem as nuvens): normal de onda animada (altura por ruido) + brilho do sol por espalhamento de MIE
// (fase Henyey-Greenstein g~0.8: lobo largo, borrado e quente) na direcao refletida com a normal da onda. Vw = direcao camera->pixel no mundo (unitaria).
// Com o sol baixo o lobo estica na vertical (coluna do por do sol). Retorna ~0..1.7 (nucleo mais forte).
float wRand(vec2 p){ return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float wNoise(vec2 p){
  vec2 i = floor(p), f = fract(p);
  float a = wRand(i), b = wRand(i + vec2(1.0, 0.0)), c = wRand(i + vec2(0.0, 1.0)), d = wRand(i + vec2(1.0, 1.0));
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(a, b, u.x) + (c - a) * u.y * (1.0 - u.x) + (d - b) * u.x * u.y;
}
float wWave(vec2 uv, float t){
  float gt = -t;
  float A = sin(wNoise(gt + uv - sin(uv.y * 0.2) + uv.x)) * 0.5;
  float B = cos(wNoise(-gt + uv + cos(uv.y * 0.2) + uv.x)) * 0.5;
  return A + B;
}
float sunWaterGlow(vec3 Vw){
  vec3 n = vec3(0.0, 1.0, 0.0);                                   // v2.8.13: normal PLANA (sem ondulacoes): brilho liso, sem ondas animadas
  vec3 R = reflect(Vw, n);
  if (R.y <= 0.0) return 0.0;
  float c = dot(R, vSunD);
  if (c < 0.5) return 0.0;
  vec3 eu = vec3(0.0, 1.0, 0.0) - vSunD * vSunD.y; float lu = length(eu);
  eu = lu > 1e-3 ? eu / lu : vec3(0.0, 0.0, 1.0);
  vec3 ea = cross(vec3(0.0, 1.0, 0.0), vSunD); float la = length(ea);
  ea = la > 1e-3 ? ea / la : vec3(1.0, 0.0, 0.0);
  vec2 tt = vec2(dot(R, ea), dot(R, eu)) / c;
  float stretch = 1.0 + 3.0 * (1.0 - smoothstep(0.05, 0.60, vSunD.y));
  float wl = (stretch - 1.0) / 3.0;
  tt.y /= stretch * (tt.y < 0.0 ? mix(1.0, 1.8, wl) : mix(1.0, 0.7, wl));   // sol baixo: estica rumo ao horizonte
  float cs = inversesqrt(1.0 + dot(tt, tt));
  float g = mix(0.9, 0.7, clamp((uSun.y - 0.06) / 0.30, 0.0, 1.0));       // 'Sol: tamanho' alarga/estreita o lobo
  float g2 = g * g;
  float m = (1.0 - g2) / (12.5663706 * pow(1.0 + g2 - 2.0 * g * cs, 1.5));
  float depth = 1.0 - exp(-2.0 * R.y);
  return m * depth * smoothstep(0.5, 0.75, cs);
}
#endif

uniform float uFresPow;   // expoente do Fresnel
uniform vec4 uLeafT;              // x = tolerancia de folhas (blocos, 0 desliga) y = quanto "fundo" a amostra anterior precisa ter visto (blocos) z = mistura do ambiente aprendido (0..1) w = reflexo da borda de cima (0..1)
uniform highp sampler2D uFill;   // v1.5.0: meia resolucao. rgb = cor com buracos de folha tapados, a = distancia (blocos) com buracos tapados
uniform vec2 uFillOn;            // x = 1 se o mapa preenchido existe neste frame
vec3 blurColor(vec2 euv){
  vec2 texel = 1.0 / uSize;
  return texture(uColor, euv).rgb * 0.4
       + texture(uColor, euv + vec2( texel.x, 0.0)).rgb * 0.15
       + texture(uColor, euv - vec2( texel.x, 0.0)).rgb * 0.15
       + texture(uColor, euv + vec2(0.0,  texel.y)).rgb * 0.15
       + texture(uColor, euv - vec2(0.0,  texel.y)).rgb * 0.15;
}
// profundidade (z de view) da superficie que o raio testa: com o mapa preenchido a folha vira bloco cheio
float surfZ(vec2 uv){
  if (uFillOn.x > 0.5) {
    ivec2 fs = textureSize(uFill, 0);
    ivec2 q = clamp(ivec2(uv * vec2(fs)), ivec2(0), fs - 1);
    return -texelFetch(uFill, q, 0).a;
  }
  return viewZ(uv);
}
vec3 reflColor(vec2 euv){
  if (uFillOn.x > 0.5) {
    vec2 t = 2.0 / uSize;
    return texture(uFill, euv).rgb * 0.4
         + texture(uFill, euv + vec2( t.x, 0.0)).rgb * 0.15
         + texture(uFill, euv - vec2( t.x, 0.0)).rgb * 0.15
         + texture(uFill, euv + vec2(0.0,  t.y)).rgb * 0.15
         + texture(uFill, euv - vec2(0.0,  t.y)).rgb * 0.15;
  }
  return blurColor(euv);
}
void main(){
  if (vSub > 0.5) discard;                 // v2.3.0: camera debaixo d'agua: nada de reflexo/nuvens/sol
#ifdef FR_PROBE
  if (vBHK.w > 3.5 && vBHK.w < 4.5) {      // v2.12.0: GOD RAYS - geracao no alvo pequeno (limpo antes: discard = sem raio)
    if (uProbeOn.x < 0.5 || vGate <= 0.0 || vSunK.x <= 0.002 || uGodU.x <= 0.0) discard;
    vec3 svg = uR * vSunD;
    if (svg.z > -0.05) discard;                                            // sol atras da camera
    vec2 sunUV = vec2(svg.x * uP.x, svg.y * uP.y) / (-svg.z) * 0.5 + 0.5;
    if (sunUV.x < -0.5 || sunUV.x > 1.5 || sunUV.y < -0.5 || sunUV.y > 1.5) discard;   // sol longe demais fora da tela
    vec2 uvg = gl_FragCoord.xy / uRT.yz;
    vec2 dlg = sunUV - uvg;
    float distg = length(vec2(dlg.x * (uSize.x / uSize.y), dlg.y));        // em alturas de tela
    int ntap = int(clamp(uGodU.y, 4.0, 48.0));
    vec2 stg = dlg * (uGodU.z / float(ntap));
    vec2 pg = uvg + stg * spH(vec3(gl_FragCoord.xy, 7.0));                 // jitter por pixel: sem faixas
    float cmg = uCloudB.z * vGate * vDim;
    bool dcl = uCloudA.x > 0.5 && uCloudB.z > 0.0 && vDim > 0.002;
    float accg = 0.0; float wg = 1.0; float wsg = 0.0;
    for (int i = 0; i < 48; i++) {
      if (i >= ntap) break;
      float opn = 0.6;                                                     // fora da tela: assume ceu parcialmente aberto
      if (pg.x > 0.0 && pg.x < 1.0 && pg.y > 0.0 && pg.y < 1.0) {
        opn = 0.0;
        if (texelFetch(uDepth, ivec2(pg * uSize), 0).r > 0.9999) {        // ceu: a luz passa
          opn = 1.0;
          if (dcl) {                                                       // nuvem tapa
            vec3 vdg = normalize(vec3((pg.x * 2.0 - 1.0) / uP.x, (pg.y * 2.0 - 1.0) / uP.y, -1.0));
            vec3 dwg = vdg * uR;
            if (dwg.y > 0.02) { vec4 clg = cloudAt(dwg); opn = 1.0 - clamp(clg.a * cmg, 0.0, 1.0); }
          }
        }
      }
      accg += opn * wg; wsg += wg; wg *= uGodU.w; pg += stg;
    }
    float shaft = smoothstep(0.25, 0.95, accg / max(wsg, 1e-3));
    float fall = 1.0 - smoothstep(0.0, 1.4, distg);                        // mais forte perto do sol
    float warm = 1.0 - smoothstep(0.04, 0.55, vSunD.y);                    // sol baixo = alaranjado
    vec3 rc = mix(vec3(1.0, 0.93, 0.80), vec3(1.0, 0.55, 0.25), warm);
    float kg = shaft * fall * fall * uGodU.x * vSunK.x * vGate * 0.45;
    if (kg <= 0.002) discard;
    oColor = vec4(rc * kg, 1.0);
    return;
  }
  if (vBHK.w > 4.5) {                      // v2.12.0: GOD RAYS - composicao aditiva em resolucao cheia (saida (rgb, 1) com blend ONE, SRC_ALPHA)
    if (uProbeOn.x < 0.5 || vGate <= 0.0 || vSunK.x <= 0.002) discard;
    vec3 grc = textureLod(uGodTex, gl_FragCoord.xy / uSize, 0.0).rgb;
    if (grc.r + grc.g + grc.b <= 0.006) discard;                           // quase todo pixel sai aqui
    grc = max(grc + (spH(vec3(gl_FragCoord.xy, vTime)) - 0.5) * (1.5 / 255.0), vec3(0.0));   // dither leve
    oColor = vec4(grc, 1.0);
    return;
  }
  if (vBHK.w > 2.5) {                      // v2.11.0: passe dos RESPINGOS DE CHUVA (resolucao cheia, aditivo: saida (rgb, 1) com blend ONE, SRC_ALPHA)
    if (vRain <= 0.002 || uProbeOn.x < 0.5 || vGate <= 0.0) discard;
    ivec2 pxr = ivec2(gl_FragCoord.xy);
    vec2 sr = (vec2(pxr) + 0.5) / uSize;
    vec3 vdr = normalize(vec3((sr.x * 2.0 - 1.0) / uP.x, (sr.y * 2.0 - 1.0) / uP.y, -1.0));
    if ((vdr * uR).y > 0.12) discard;                                      // v2.11.2: bem acima do horizonte nao ha chao (sai sem ler nada)
    float dr = texelFetch(uDepth, pxr, 0).r;
    if (dr > 0.9999) discard;                                              // ceu
    float zr = -uAB.y / (dr * 2.0 - 1.0 + uAB.x);                          // z de vista (negativo)
    float distr = -zr;
    if (distr > 28.0) discard;
    vec3 Pr = vec3((sr.x * 2.0 - 1.0) * distr / uP.x, (sr.y * 2.0 - 1.0) * distr / uP.y, zr);   // mesma conta do viewPos, sem reler a profundidade
    vec3 wr = Pr * uR;                                                     // posicao relativa a camera, no mundo (y pra cima)
    float spr = nlRainSplash(wr.xz, vTime, distr < 14.0 ? 2.0 : 1.0);
    if (spr <= 0.01) discard;                                              // quase todo pixel sai aqui
    vec3 cr = texelFetch(uColor, pxr, 0).rgb;
    if (waterness(cr) > 0.35 || (cr.b >= cr.r - 0.03 && waterAvg(pxr) > 0.30)) discard;   // nunca na agua
    if (dot(normalAtR(pxr, 1), vUp) < 0.9) discard;                        // so face de cima
    for (int k = 0; k < 3; k++) {                                          // teto: superficie visivel na posicao 2 / 3.5 / 5.5 blocos acima do ponto
      float hk = k == 0 ? 2.0 : (k == 1 ? 3.5 : 5.5);
      vec3 Q = Pr + vUp * hk;
      if (Q.z < -0.1) {
        vec2 uq = vec2(Q.x * uP.x, Q.y * uP.y) / (-Q.z) * 0.5 + 0.5;
        if (uq.x > 0.0 && uq.x < 1.0 && uq.y > 0.0 && uq.y < 1.0) {
          float dq = texelFetch(uDepth, ivec2(uq * uSize), 0).r;
          if (dq <= 0.9999) {
            float zq = -uAB.y / (dq * 2.0 - 1.0 + uAB.x);
            if (zq > Q.z - 0.5 && zq < Q.z + 1.5) discard;                 // (zq negativo: mais perto = mais proximo de zero)
          }
        }
      }
    }
    float fdr = 1.0 - smoothstep(10.0, 28.0, distr);
    vec3 spc = vec3(0.75, 0.88, 1.0) * spr * vRain * fdr * 0.22;
    oColor = vec4(spc, 1.0);
    return;
  }
  if (vBHK.w > 1.5) {                      // v2.10.0: passe do CEU ESPACIAL do End (resolucao cheia). Saida (rgb = cor*k + cadentes, a = 1-k); blend ONE, SRC_ALPHA: dst*(1-k) + rgb
    if (uProbeOn.x < 0.5 || vGate <= 0.0) discard;
    float ks = clamp(uEnd.y, 0.0, 1.0);
    float ns = uEnd.w;
    if (ks <= 0.002 && ns <= 0.002) discard;
    ivec2 pxf = ivec2(gl_FragCoord.xy);
    if (texelFetch(uDepth, pxf, 0).r <= 0.9999) discard;                   // so ceu/vazio (terreno nao e tocado)
    vec2 suvf = (vec2(pxf) + 0.5) / uSize;
    vec3 vdf = normalize(vec3((suvf.x * 2.0 - 1.0) / uP.x, (suvf.y * 2.0 - 1.0) / uP.y, -1.0));
    vec3 dwf = vdf * uR;
    vec3 colf = vec3(0.0);
    if (ks > 0.002) colf = (spaceNeb(dwf) + spaceStars(dwf, vTime)) * ks;
    if (ns > 0.002 && uEnd.z > 0.5) colf += shootStars(dwf, uEnd.z) * ns;
    colf = max(colf + (bhHash(gl_FragCoord.xy + fract(vTime)) - 0.5) * (1.5 / 255.0), vec3(0.0));   // dither leve: sem faixas no degrade da nebulosa
    oColor = vec4(colf, 1.0 - ks);
    return;
  }
  if (vBHK.w > 0.5) {                      // v2.9.1: passe SO do buraco negro, resolucao cheia. Saida (rgb = emissao R, a = transmitancia T); blend ONE, SRC_ALPHA: dst*T + R
    if (uProbeOn.x < 0.5 || vGate <= 0.0 || uBH.x <= 0.0 || vBHK.z <= 0.002) discard;
    ivec2 pxb = ivec2(gl_FragCoord.xy);
    vec2 suvb = (vec2(pxb) + 0.5) / uSize;
    vec3 vdb = normalize(vec3((suvb.x * 2.0 - 1.0) / uP.x, (suvb.y * 2.0 - 1.0) / uP.y, -1.0));
    vec3 dwb = vdb * uR;
    if (dot(dwb, vBHD) < vBHK.y) discard;                                  // fora do disco: nem le a profundidade
    if (texelFetch(uDepth, pxb, 0).r <= 0.9999) discard;                   // so no ceu
    vec4 bhb = blackHole(dwb, false);
    if (bhb.a <= 0.002 && bhb.r + bhb.g + bhb.b <= 0.002) discard;
    oColor = vec4(bhb.rgb, 1.0 - clamp(bhb.a, 0.0, 1.0));
    return;
  }
#endif
  // v2.7.0: no alvo reduzido cada pixel representa um bloco da cena em resolucao cheia: le a profundidade/cor do pixel central do bloco
  ivec2 px = (uRT.x > 0.5) ? min(ivec2(gl_FragCoord.xy / uRT.yz * uSize), ivec2(uSize) - ivec2(1)) : ivec2(gl_FragCoord.xy);
  float d0 = texelFetch(uDepth, px, 0).r;
  if (d0 > 0.9999) {                                                                                   // céu
    if (uParams2.z > 0.5) { oColor = vec4(0.0, 0.0, 1.0, 1.0); return; }
#ifdef FR_PROBE
    // v1.9.0 NUVENS NO CEU VISIVEL: o reflexo e o ceu mostram as MESMAS nuvens (direcao do mundo do pixel). So com a matriz da camera valida.
    // v2.5.0: portao/sol/fade vem do VS e as nuvens saem do cache da cupula (1 leitura); ceu limpo e sem sol visivel = discard direto.
    if (uProbeOn.x > 0.5 && vGate > 0.0) {
      bool doSun = uSun.x > 0.0 && vSunK.x > 0.002;
      bool doCloud = uCloudA.x > 0.5 && uCloudB.z > 0.0 && vDim > 0.002;
      bool doBH = false;                                    // v2.9.2: o buraco negro sai SEMPRE no passe proprio (resolucao cheia, por cima da neblina)
      if (doSun || doCloud || doBH) {
        vec2 suv = (vec2(px) + 0.5) / uSize;
        vec3 vd = normalize(vec3((suv.x * 2.0 - 1.0) / uP.x, (suv.y * 2.0 - 1.0) / uP.y, -1.0));
        vec3 dws = vd * uR;
        // v2.7.0: acumula (cor pre-multiplicada cR, transmitancia cT): cena*cT + cR. Direto: grava o resultado; alvo reduzido: grava (cR, 1-cT) e a composicao aplica na cena
        vec3 cR = vec3(0.0); float cT = 1.0; bool paint = false;
        if (doSun) {                                          // v2.3.0: sol proprio (fica ATRAS das nuvens)
          vec4 sp = sunSprite(dws, 1.0, vSunK.z, 0.0);
          float sa = sp.a * vSunK.x * vGate;
          if (sa > 0.002) { float sk2 = clamp(sa, 0.0, 1.0); cR = sp.rgb * uSun.x * sk2; cT = 1.0 - sk2; paint = true; }
        }
        if (doSun && dws.y < -0.003 && uWater.x > 0.0) {      // v2.8.10: agua aberta longe (a profundidade dela cai como 'ceu'): brilho do sol tambem aqui
          vec3 cws = texelFetch(uColor, px, 0).rgb;
          // v2.8.11: SO POR CIMA D'AGUA. Debaixo d'agua a tela toda tem a mesma cor (neblina d'agua) e isso passava como 'mar'. Por cima, o mar tem cor
          // diferente do ceu logo acima do horizonte (mesmo azimute). Sem horizonte visivel/sem essa diferenca: sem brilho.
          float hOk = 0.0;
          {
            vec2 hxz = dws.xz; float hl = length(hxz);
            if (hl > 0.05) {
              vec3 hd = normalize(vec3(hxz.x / hl, 0.03, hxz.y / hl));
              vec3 hv = uR * hd;
              if (hv.z < -0.05) {
                vec2 huv = vec2(hv.x * uP.x, hv.y * uP.y) / (-hv.z) * 0.5 + 0.5;
                if (huv.x > 0.02 && huv.x < 0.98 && huv.y > 0.02 && huv.y < 0.98 && textureLod(uDepth, huv, 0.0).r > 0.9999) {
                  hOk = smoothstep(0.15, 0.35, length(texelFetch(uColor, px, 0).rgb - textureLod(uColor, huv, 0.0).rgb));
                }
              }
            }
          }
          if (hOk > 0.0 && waterness(cws) > 0.35) {
            float cosi = clamp(-dws.y, 0.0, 1.0);
            float fr = 0.2 + 0.8 * pow(1.0 - cosi, 5.0);
            float gw = sunWaterGlow(dws);
            float kw = gw * vSunK.x * vSunK.y * vGate * uSun2.x * clamp(0.5 + fr * 1.5, 0.0, 1.0) * 0.65 * hOk;
            if (kw > 0.002) {
              float wm = 1.0 - smoothstep(0.04, 0.55, vSunD.y);
              vec3 tn = mix(vec3(1.0, 0.97, 0.90), vec3(1.0, 0.72, 0.46), wm);
              tn = mix(tn, vec3(1.0, 0.98, 0.93), smoothstep(0.9, 2.2, gw) * 0.6);
              float kq = clamp(kw, 0.0, 1.0);
              cR = cR * (1.0 - kq) + tn * uSun.x * kq; cT *= (1.0 - kq); paint = true;
            }
          }
        }
        if (doBH) {                                           // v2.9.0: buraco negro: a sombra tapa o ceu (oclusao), o brilho soma
          vec4 bhc = blackHole(dws, false);
          if (bhc.a > 0.002 || bhc.r + bhc.g + bhc.b > 0.002) { cR = cR * (1.0 - bhc.a) + bhc.rgb; cT *= (1.0 - bhc.a); paint = true; }
        }
        if (doCloud && dws.y > 0.02) {
          vec4 cl = cloudAt(dws);
          float cm = uCloudB.z * vGate * vDim;
          if (cl.a * cm > 0.002) { cR = cR * (1.0 - cl.a * cm) + cl.rgb * cm; cT *= (1.0 - cl.a * cm); paint = true; }
        }
        if (paint) {
          if (uRT.x > 0.5) oColor = vec4(frSanB(cR, vec3(0.0)), frSanA(1.0 - cT));
          else { vec3 b0 = texelFetch(uColor, px, 0).rgb; oColor = vec4(frSanB(b0 * cT + cR, b0), 1.0); }
          return;
        }
      }
    }
#endif
    discard;
  }
  vec3 P = viewPos(px);
  if (uParams2.z > 0.5 && uParams2.z < 1.5) { oColor = vec4(vec3(clamp(-P.z / 64.0, 0.0, 1.0)), 1.0); return; }
  vec3 c0 = texelFetch(uColor, px, 0).rgb;
  bool isW = uWater.x > 0.0 && waterness(c0) > 0.35;      // v2.1.1: pixel de agua (pela cor)
  if (!isW && uWater.x > 0.0 && c0.b >= c0.r - 0.03 && waterAvg(px) > 0.30) isW = true;   // v2.8.3: raso claro / agua esverdeada / textura do fundo: vizinhanca decide
  if (!isW) discard;                      // v2.14.0: SO A AGUA REFLETE (chao e paredes desligados)
  float distP = -P.z;
  if (uMaxDist > 0.0 && distP > uMaxDist) discard;     // v2.7.0: alem da distancia maxima nem entra no ray-march
  vec3 N = isW ? vUp : normalAtR(px, int(clamp(distP / 12.0, 1.0, 3.0)));     // v2.0.2: base maior p/ chao distante
  float floorCos = uParams.w - 0.10 * smoothstep(8.0, 40.0, distP);   // v2.0.2: limiar relaxado com a distancia
  float up = isW ? 1.0 : dot(N, vUp);
  if (uParams2.z > 1.5) { oColor = vec4(up >= floorCos ? vec3(0.0, 1.0, 0.0) : vec3(N.xy * 0.5 + 0.5, 0.0), 1.0); return; }
  vec3 V = normalize(P);
  // v2.1.0 AGUA (skywaterreflection2): SEM ondas = normal do reflexo plana (o "pra cima" do mundo), em vez da normal ruidosa da profundidade;
  // e Fresnel de Schlick com rugosidade (F0 0.0023, max 1-0.304): de frente quase nao reflete (a textura original aparece), so em angulo rasante.
  vec3 Nr = isW ? vUp : N;
  vec3 R = reflect(V, Nr);
  float F0 = isW ? mix(0.20, 0.0023, uWater.w) : uParams3.x;     // v2.2.0: Fresnel proprio da agua (w=0: F0 0.20..1.0 = reflexo forte c/ nuvens; w=1: Schlick do Skywater)
  float Fmax = isW ? mix(1.0, 0.696, uWater.w) : 1.0;
  float fres = F0 + (Fmax - F0) * pow(1.0 - clamp(dot(Nr, -V), 0.0, 1.0), isW ? 5.0 : uFresPow);
  if (isW) fres *= uWater.x;
  fres *= (uMaxDist > 0.0) ? 1.0 - smoothstep(0.7 * uMaxDist, uMaxDist, distP) : 1.0;   // v2.7.0: some suavemente nos ultimos 30% da distancia maxima
  float edgeFloor = isW ? 1.0 : smoothstep(floorCos, 1.0, up);
  // v2.7.1: o TESTE DE PLANARIDADE foi removido (so servia p/ folhas): em chao distante/rasante os vizinhos falhavam e o reflexo apagava conforme o angulo.
  float stepLen = uParams.y; float lastStep = stepLen; float prevDiff = -1.0;
  vec3 pos = P + N * 0.02;
  vec2 uv = vUV; float hit = 0.0;
  int steps = isW ? 0 : int(uParams2.x);       // agua: sem ray-march (so ceu/nuvens)
  for (int i = 0; i < 64; i++) {
    if (i >= steps) break;
    lastStep = stepLen; pos += R * stepLen; stepLen *= 1.10;
    if (pos.z > -0.05) break;
    float izr = 1.0 / (-pos.z);
    uv = vec2(pos.x * uP.x, pos.y * uP.y) * izr * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;
    float sz = surfZ(uv);
    float diff = sz - pos.z;                      // >0: o raio passou atrás da superfície
    float tAllow = uParams.z * clamp(-pos.z / 10.0, 0.4, 1.5) + abs(R.z) * lastStep;   // espessura + extensão do passo
    if (diff > 0.0 && diff < tAllow && prevDiff <= 0.0) { hit = 1.0; break; }          // só conta se o raio estava na FRENTE antes
    // v2.7.1: a TOLERANCIA DE FOLHAS foi removida. Ela contava como acerto qualquer superficie ate ~2.5 (ate 7.5 de perto) blocos atras do raio,
    // sem refinamento: o raio "batia" em bordas de morros/arvores/paredes por engano e o reflexo mostrava a cor errada no lugar do ceu+nuvens.
    prevDiff = diff;
  }
  if (hit > 0.5) {
    // refinamento binário entre o último ponto antes e o primeiro depois da superfície (tira o "esticado" do reflexo)
    vec3 lo = pos - R * lastStep, hi = pos;
    for (int k = 0; k < 4; k++) {
      vec3 mid = (lo + hi) * 0.5;
      vec2 muv = vec2(mid.x * uP.x / (-mid.z), mid.y * uP.y / (-mid.z)) * 0.5 + 0.5;
      if (surfZ(muv) - mid.z > 0.0) hi = mid; else lo = mid;
    }
    uv = vec2(hi.x * uP.x / (-hi.z), hi.y * uP.y / (-hi.z)) * 0.5 + 0.5;
  }
  vec2 euv = clamp(uv, 0.0, 1.0);
  float edge = smoothstep(0.0, 0.12, min(min(euv.x, 1.0-euv.x), min(euv.y, 1.0-euv.y)));
  float base = uParams.x * fres * edgeFloor;
  float sinE = dot(R, vUp);                        // >0: o reflexo aponta pra cima (céu)
  vec3 refl; float w; float geoOcc = 0.0;
  if (hit > 0.5) {
    refl = reflColor(euv); w = base * edge;
  } else if (sinE > 0.0) {
    // raio escapou: reflete o CÉU. 1) se a direção refletida cai num pixel de céu visível, usa ele (pega sol e nuvens);
    // 2) senão usa a cor do céu aprendida por elevação.
    float e = asinN(sinE);
    vec4 sk = texture(uSky, vec2(e * (63.0 / 64.0) + 0.5 / 64.0, 0.25));   // linha 0 (ceu)
    if (sk.a < 0.3) {
      // bin ainda não aprendido (ex.: zênite quando nunca se viu o céu lá em cima): usa o bin aprendido mais próximo.
      // v2.6.1: a busca (ate 63 iteracoes x 2 leituras POR PIXEL, na tela inteira olhando pra agua/chao) agora e' feita 1x por bin num passe de 64 pixels (uSkyFill).
      vec4 tf = texelFetch(uSkyFill, ivec2(int(e * 63.0 + 0.5), 0), 0);
      if (tf.a > 0.3) sk = tf;
    }
    vec3 sc = sk.rgb; float conf = smoothstep(0.0, 0.35, sk.a); bool onSky = false; bool onGeo = false;
    float geoDev = 0.0;   // v2.7.1: o quanto o que a memoria DIRECIONAL (probe/borda) viu nessa direcao NAO e ceu (0..1); so isso apaga as nuvens
    if (R.z < -0.02) {
      vec2 duv = vec2(R.x * uP.x, R.y * uP.y) / (-R.z) * 0.5 + 0.5;
      if (duv.x > 0.02 && duv.x < 0.98 && duv.y > 0.02 && duv.y < 0.98) {
        float dd = textureLod(uDepth, duv, 0.0).r;
        if (dd > 0.9999) { sc = texture(uColor, duv).rgb; conf = 1.0; onSky = true; }
        else if (isW) {
          // v2.3.0: a agua nao faz ray-march; se a direcao refletida cai em terreno/arvore VISIVEL na tela, reflete isso (antes pintava
          // ceu + nuvens por cima do terreno, e as nuvens pareciam estar "embaixo" da agua).
          // v2.8.3: o reflexo da agua usa so a DIRECAO (sem a posicao do ponto d'agua). Objeto MAIS PERTO da camera que o ponto d'agua nao pode ser refletido nele
          // (o raio refletido segue pra longe da camera): era o que pintava copa/tronco proximos em agua distante. Longe o bastante = reflete; perto = ceu.
          float dq = uAB.y / (dd * 2.0 - 1.0 + uAB.x);
          float okQ = smoothstep(0.55 * distP, 0.95 * distP, dq);
          sc = mix(sc, blurColor(duv), okQ); conf = mix(conf, 1.0, okQ);
          if (okQ > 0.5) { onGeo = true; geoOcc = 1.0; }
        }
      }
    }
    // v1.6.3: o raio saiu da tela (ex.: olhando pro chao a copa fica ACIMA do quadro). Usa o que ja foi visto nessa elevacao
    // (linha 1 da LUT: media de tudo acima do horizonte = copa + ceu na proporcao certa), em vez de so azul de ceu.
    if (!onSky && !onGeo && uLeafT.z > 0.0) {
      vec4 ev = texture(uSky, vec2(e * (63.0 / 64.0) + 0.5 / 64.0, 0.75));
      if (ev.a > 0.3) { sc = mix(sc, ev.rgb, uLeafT.z); conf = max(conf, smoothstep(0.0, 0.35, ev.a)); }
    }
#ifdef FR_PROBE
    // v1.8.0 PROBE: direcao do raio no MUNDO = R^T * (direcao no view). Usa o que a tela ja viu naquela direcao (copa, morros, ceu),
    // mesmo que agora esteja fora do quadro. So vale se a matriz bater com o "pra cima" estimado (autovalidacao).
    if (!onSky && !onGeo && uProbeOn.x > 0.5) {
      vec3 dw = R * uR;
      float g = vGate;
      if (g > 0.0 && dw.y > 0.02) {
        float pe = asinN(dw.y);
        float pa = atan2f(dw.x, dw.z) * 0.15915494 + 0.5;
        vec4 pr = texture(uProbe, vec2(pa, pe));
        if (pr.a < 0.3) {
          // direcao nunca vista (ex.: copa quase em cima de voce, que so foi vista de longe): herda o que foi visto na MESMA direcao
          // horizontal em elevacoes menores (a copa "sobe"), em vez de cair no azul do ceu.
          for (int k = 1; k <= 6; k++) {
            float pe2 = pe - 0.04 * float(k);
            if (pe2 < 0.0) break;
            vec4 t2 = texture(uProbe, vec2(pa, pe2));
            if (t2.a > 0.3) { pr = t2; break; }
          }
        }
        float pw = smoothstep(0.05, 0.4, pr.a) * g * uProbeOn.y;
        sc = mix(sc, pr.rgb, pw); conf = mix(conf, 1.0, pw);
        geoDev = max(geoDev, pw * smoothstep(0.10, 0.30, length(pr.rgb - sk.rgb)));
      }
    }
#endif
    // v1.7.0 BORDA: o raio saiu pelo TOPO do quadro. Se a linha de cima da tela esta acima do horizonte do mundo (ceu/copa),
    // reflete a cor dessa linha na coluna onde o raio saiu, em vez de so a media do ambiente: a copa que ainda aparece no alto
    // do quadro continua refletida mesmo quando o resto dela ja saiu da tela. Olhando pro chao (linha de cima abaixo do
    // horizonte) isso nao faz nada: ai nao existe nenhuma copa na tela pra copiar.
    if (!onSky && !onGeo && uLeafT.w > 0.0 && uv.y > 1.0) {
      vec2 tuv = vec2(clamp(uv.x, 0.03, 0.97), 0.985);
      vec3 dT = normalize(vec3((tuv.x * 2.0 - 1.0) / uP.x, (tuv.y * 2.0 - 1.0) / uP.y, -1.0));
      float elT = dot(dT, vUp);                       // >0: a linha de cima esta acima do horizonte
      if (elT > 0.03) {
        float w2 = uLeafT.w * smoothstep(0.03, 0.2, elT);
        vec3 tcol = blurColor(tuv);
        geoDev = max(geoDev, w2 * smoothstep(0.10, 0.30, length(tcol - sk.rgb)));
        sc = mix(sc, tcol, w2);
        conf = mix(conf, 1.0, w2);
      }
    }
    // v1.8.4 NUVENS: aplicadas por ULTIMO (a BORDA acima troca sc pela linha de cima da tela quando o raio sai pelo topo - o caso
    // comum olhando pra frente - e apagava as nuvens). Sobre o ceu VISIVEL refletido (onSky) e onde o resultado ainda e "ceu".
    // Com a matriz da camera (a do probe) as nuvens ficam presas ao mundo; sem ela (ou sem probe) usam o "pra cima" estimado + yaw
    // da camera (acompanham o giro, mas aparecem).
    if (uCloudA.x > 0.5) {
      vec3 dwc = vec3(0.0, 1.0, 0.0); float gc = 0.0;
#ifdef FR_PROBE
      if (uProbeOn.x > 0.5) {
        dwc = R * uR;
        gc = vGate;
      }
#endif
      if (gc <= 0.0) {
        vec3 fw = vec3(0.0, 0.0, -1.0); fw = normalize(fw - dot(fw, vUp) * vUp);
        vec3 rt = cross(fw, vUp);
        dwc = vec3(dot(R, rt), dot(R, vUp), dot(R, fw)); gc = 1.0;
      }
      if (gc > 0.0 && dwc.y > 0.02) {
        // v2.7.1: antes comparava `sc` (ja misturada com o AMBIENTE medio da elevacao e com o probe) com a LUT do ceu: bastava ter copa/morro
        // naquela faixa de elevacao pra `sc` se afastar do ceu e as nuvens SUMIREM mesmo com o raio apontando pro ceu aberto.
        float skyness = onSky ? 1.0 : (onGeo ? 0.0 : 1.0 - geoDev);
        if (skyness > 0.01 && vDim > 0.002) {
          vec4 cl = cloudAt(dwc);                               // v2.5.0: 1 leitura do cache da cupula
          float cm = skyness * gc * vDim;
          sc = sc * (1.0 - cl.a * cm) + cl.rgb * cm;
          conf = mix(conf, 1.0, vDim);   // v2.8.0: com as nuvens desligadas pela dimensao, a confianca vem so do ceu aprendido
        }
      }
    }
    refl = sc; w = base * uParams3.y * conf;
  } else {
    refl = reflColor(euv); w = base * 0.35 * edge;
  }
  vec3 baseC = c0;
  if (isW && uWater.y > 0.0 && uRT.x < 0.5) {   // v2.7.0: no alvo reduzido isto e' feito na composicao, com a cor em resolucao cheia
    // v2.2.0 AGUA TRANSPARENTE: a cor ja vem com a agua misturada (c = fundo*(1-a) + azul*a). Desfaz a mistura estimando o azul da agua e a
    // opacidade a (uWater.z): fundo ~ (c - a*azul)/(1-a). Com transparencia 1 o azul some e a textura original do fundo aparece; o reflexo
    // (Fresnel) e' aplicado por cima disso.
    float wa = clamp(uWater.z, 0.0, 0.9);
    vec3 S = (baseC - wa * vec3(0.25, 0.46, 0.89)) / (1.0 - wa);
    S = clamp(max(S, baseC * 0.35), 0.0, 1.0);
    baseC = mix(baseC, S, uWater.y);
  }
  // v2.7.0: mesma conta de antes escrita como (cor pre-multiplicada Rr, transmitancia Tr): resultado = cena*Tr + Rr
  float wc = clamp(w, 0.0, 1.0);
  vec3 Rr = refl * wc; float Tr = 1.0 - wc;
#ifdef FR_PROBE
  // v2.8.8 REFLEXO DO SOL. Agua: brilho (glitter) com faiscas, sem disco. Chao: mancha redonda e macia usando o espelho do PLANO (nao a normal de cada pixel).
  // So quando o sol nao esta atras de terreno visivel (vSunK.y). A agua tambem respeita geoOcc (direcao refletida cai em terreno da tela).
  if (uSun.x > 0.0 && uProbeOn.x > 0.5) {
    float amt = isW ? uSun2.x : uSun2.y;
    float gS = vGate;
    if (amt > 0.0 && gS > 0.0 && vSunK.x > 0.002) {
      float base0 = vSunK.x * vSunK.y * gS * amt;
      float k = 0.0; float gv = 0.0;
      if (isW) {
        if (geoOcc < 0.5 && sinE > 0.0) {
          gv = sunWaterGlow(V * uR);
          k = gv * base0 * clamp(0.5 + fres * 1.5, 0.0, 1.0) * 0.65;
        }
      } else {
        float gl = sunGlow(reflect(V, vUp) * uR, vSunK.w);
        k = gl * base0 * mix(0.6, 1.0, clamp(fres, 0.0, 1.0)) * edgeFloor * uParams.x * (1.0 - 0.75 * hit) * 0.55;
      }
      if (k > 0.002) {
        float warm = 1.0 - smoothstep(0.04, 0.55, vSunD.y);   // sol baixo = brilho alaranjado
        vec3 tint = mix(vec3(1.0, 0.97, 0.90), vec3(1.0, 0.72, 0.46), warm);
        tint = mix(tint, vec3(1.0, 0.98, 0.93), smoothstep(0.9, 2.2, gv) * 0.6);   // nucleo mais branco
        float kc = clamp(k, 0.0, 1.0);
        Rr = Rr * (1.0 - kc) + tint * uSun.x * kc; Tr *= (1.0 - kc);
      }
    }
  }
  // v2.9.2 REFLEXO DO BURACO NEGRO: espelho do PLANO (como a mancha do sol no chao), versao barata do shader (sem fbm); so onde o raio escapa pro ceu. Menu: bh_refl
  if (uEnd.x > 0.0 && uBH.x > 0.0 && vBHK.z > 0.002 && uProbeOn.x > 0.5 && vGate > 0.0 && hit < 0.5 && (!isW || geoOcc < 0.5)) {
    vec3 Rm = reflect(V, vUp);
    if (dot(Rm, vUp) > 0.0) {
      vec3 Rw = Rm * uR;
      if (dot(Rw, vBHD) >= vBHK.y) {
        vec4 bhr = blackHole(normalize(Rw), true);
        float wB = clamp(uParams.x * edgeFloor * mix(0.45, 1.0, clamp(fres, 0.0, 1.0)) * uEnd.x, 0.0, 1.0);
        float kB = clamp(bhr.a, 0.0, 1.0) * wB;
        Rr = Rr * (1.0 - kB) + bhr.rgb * wB; Tr *= (1.0 - kB);
      }
    }
  }
#endif
  float tt = clamp(uParams2.y * edgeFloor, 0.0, 1.0);
  Rr = Rr * (1.0 - tt) + vec3(1.0, 0.0, 1.0) * tt; Tr *= (1.0 - tt);
  oColor = (uRT.x > 0.5) ? vec4(frSanB(Rr, vec3(0.0)), frSanA(1.0 - Tr)) : vec4(frSanB(baseC * Tr + Rr, baseC), 1.0);
}
)GLSL";

// passe que estima o "pra cima" do mundo e guarda no estado 1x1 (com histerese p/ não perder em certos ângulos)
static const char* kUpVS = R"GLSL(
void main(){
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  gl_Position = vec4(p*2.0-1.0, 0.0, 1.0);
}
)GLSL";
static const char* kUpFS = R"GLSL(
uniform mat3 uR;          // v1.9.1: matriz de view capturada (mundo -> view), a mesma do probe
uniform vec2 uProbeOn;    // x = 1 se ha matriz
uniform highp sampler2D uColor;
uniform highp sampler2D uSky;   // v2.5.2: LUT do ceu aprendido (seco): ceu visivel que nao bate com ela = visto atraves da agua
uniform int uTick;        // v2.8.4: contador de quadros (decaimento lento da confianca)
uniform float uSubMode;   // v2.3.0: 0 desliga | 1 liga (v2.7.1: o modo "forte" foi removido)
out vec4 oC;
void main(){
  vec3 prevUp = getUp();
  vec3 up; float c = estimateUp(up, prevUp);
  vec3 res = prevUp;
  float tr = getTrust();
  vec3 mu0 = uR * vec3(0.0, 1.0, 0.0);
  bool haveM = uProbeOn.x > 0.5 && length(vec2(mu0.y, mu0.z)) > 0.5;
  vec3 matUp0 = normalize(vec3(0.0, mu0.y, mu0.z));
  // sobe rapido quando matriz e chao concordam; desce DEVAGAR e so com muito consenso discordante (olhando reto, uma parede/morro
  // de frente da evidencia forte mas errada - antes isso derrubava a confianca e matava nuvens/reflexo)
  if (haveM && c >= 8.0 && dot(matUp0, up) > 0.97) tr = mix(tr, 1.0, 0.2);
  // v2.8.4: antes descia 0.004/quadro sempre que >= 14 amostras formavam uma superficie "plana" discordando da matriz. Parede/morro/tronco de FRENTE
  // olhando pra cima passam no filtro do estimador (n.y >= -0.05) e viram um "chao" falso: a confianca caia em ~1.5 s, o portao das nuvens (vGate)
  // fechava e elas sumiam; so voltava quando um chao grande aparecia. Agora: so desce a cada 8 quadros (1/255 por vez; o estado e' RGBA8, entao
  // passos menores que 1/255 seriam arredondados pra zero) e so com discordancia forte (dot < 0.6).
  else if (haveM && c >= 14.0 && dot(matUp0, up) < 0.6 && (uTick & 7) == 0) tr = max(tr - 1.0 / 255.0, 0.0);
  if (haveM && tr > 0.6) {
    res = matUp0;                                                        // matriz confiavel: segue a camera sem atraso
  } else if (c >= 3.0) {
    if (dot(up, prevUp) > 0.94) res = normalize(mix(prevUp, up, 0.5));   // mudança pequena: suaviza
    else if (c >= 8.0) res = up;                                         // mudança grande: só com bastante consenso
  } else if (uProbeOn.x > 0.5) {
    // v1.9.1: SEM chao na tela (olhando pra cima/ceu) o "pra cima" ficava velho (nao acompanhava a camera), a matriz deixava de
    // bater e as nuvens/probe sumiam. Se a matriz JA concordava com o ultimo "pra cima" medido no chao, passa a seguir a matriz.
    // (Se a matriz estiver errada nunca concorda, e o estimador do chao continua mandando.)
    vec3 mu = uR * vec3(0.0, 1.0, 0.0);
    vec3 matUp = normalize(vec3(0.0, mu.y, mu.z));
    if (length(vec2(mu.y, mu.z)) > 0.5 && dot(prevUp, matUp) > 0.93) res = matUp;
  }
  // v2.3.0 CAMERA SUBMERSA. Sinais (grade 8x6, so pixels opacos): A) agua (azul dominante) ACIMA do horizonte (de fora d'agua a agua so aparece
  // abaixo do horizonte); C) sem ceu na tela e quase tudo "frio" (R bem menor que G e B); B) REMOVIDO na v2.7.1 (terreno
  // acima do horizonte "frio" = neblina/montanha distante/noite: falso positivo que desligava TODO o reflexo e as nuvens por ~1 s). Histerese: liga em ~3 frames, desliga em ~10.
  float subPrev = texelFetch(uUpTex, ivec2(0, 0), 0).a;
  float subNew = 0.0;
  if (uSubMode > 0.5) {
    float nSky = 0.0, nOpq = 0.0, nCool = 0.0, nWA = 0.0, nSkyL = 0.0, nSkyDev = 0.0, nHor = 0.0;
    for (int k = 0; k < 48; k++) {
      vec2 f = vec2((float(k % 8) + 0.5) / 8.0, (float(k / 8) + 0.5) / 6.0);
      ivec2 spx = ivec2(f * uSize);
      if (texelFetch(uDepth, spx, 0).r > 0.9999) {
        nSky += 1.0;
        // v2.5.2: olhando pra cima debaixo d'agua so ha ceu (tingido) na tela; os sinais A/B/C nao pegavam e sol/nuvens voltavam.
        // Compara o ceu visivel com a LUT aprendida a seco (o aprendizado fica parado enquanto submerso).
        vec3 vds = normalize(vec3((f.x * 2.0 - 1.0) / uP.x, (f.y * 2.0 - 1.0) / uP.y, -1.0));
        float els = dot(vds, res);   // v2.8.5: 'res' = pra cima DESTE quadro (prevUp e' do quadro anterior, em outro referencial de camera)
        if (els > 0.05) {
          int bi = int(clamp(asin(clamp(els, 0.0, 1.0)) / 1.5707963, 0.0, 1.0) * 63.0 + 0.5);
          vec4 lt = texelFetch(uSky, ivec2(bi, 0), 0);
          if (lt.a > 0.3) {
            vec3 cs = texelFetch(uColor, spx, 0).rgb;
            nSkyL += 1.0;
            // v2.8.6: o ceu de debaixo d'agua e' MAIS ESCURO que o ceu aprendido a seco. Olhando pro sol o halo/brilho do vanilla deixa o ceu MAIS CLARO
            // que a LUT (que so conhece a elevacao, nao o azimute): isso contava como "ceu diferente e frio" em >= 70% das amostras, ligava o estado submerso
            // e o passe inteiro (nuvens + sol proprio) era descartado - aparecia o sol branco do jogo. Agora so conta se for mais escuro.
            if (length(cs - lt.rgb) > 0.15 && (min(cs.g, cs.b) - cs.r) > 0.05 && dot(cs, vec3(0.2125, 0.7154, 0.0721)) < dot(lt.rgb, vec3(0.2125, 0.7154, 0.0721)) - 0.03) nSkyDev += 1.0;
          }
        }
        continue;
      }
      vec3 c = texelFetch(uColor, spx, 0).rgb;
      vec3 vd = normalize(vec3((f.x * 2.0 - 1.0) / uP.x, (f.y * 2.0 - 1.0) / uP.y, -1.0));
      float el = dot(vd, res);     // v2.8.5: idem
      float wn = smoothstep(0.06, 0.20, c.b - c.r) * smoothstep(-0.06, 0.0, c.b - c.g);
      bool cool = (min(c.g, c.b) - c.r) > 0.05;
      nOpq += 1.0; if (cool) nCool += 1.0;
      if (el > 0.05 && wn > 0.35) nWA += 1.0;
      if (el > -0.10) nHor += 1.0;     // v2.8.1: amostras no horizonte ou acima (ate ~6 graus abaixo)
    }
    bool subA = nWA >= 3.0;
    // v2.8.1: OLHANDO RETO PRA BAIXO (nenhum ceu e nenhuma amostra perto do horizonte na tela) o sinal C nao distingue "camera dentro d'agua" de
    // "olhando a agua de cima": a tela inteira e' agua azulada nos dois casos. Antes isso ligava o estado submerso e o passe INTEIRO era descartado
    // (reflexo some, e o FPS sobe porque nada e' desenhado). Agora, nesse caso o estado fica CONGELADO no valor anterior: quem estava fora d'agua
    // continua com reflexo; quem estava submerso continua submerso. A decisao volta a ser tomada assim que a camera sobe e aparece horizonte/ceu.
    bool lookDown = nSky < 0.5 && nOpq >= 12.0 && nHor < 3.0;
    bool subC = nSky < 0.5 && nOpq >= 12.0 && nCool >= 0.85 * nOpq && !lookDown;
    bool subD = nSkyL >= 4.0 && nSkyDev >= 0.7 * nSkyL;                 // v2.5.2: ceu visivel todo diferente do ceu aprendido a seco e frio
    bool dry = nSkyL >= 3.0 && nSkyDev <= 0.2 * nSkyL;                   // v2.5.2: evidencia POSITIVA de que esta fora d'agua (ceu igual ao aprendido)
    // v2.8.7: subD (ceu visivel diferente da LUT) NAO liga mais o estado submerso. A LUT so conhece a ELEVACAO; no por do sol a cor do ceu muda muito com o AZIMUTE
    // (lado do sol: laranja/claro; lado oposto: azul escuro). Virar a camera de um lado pro outro fazia >= 70% das amostras divergirem da LUT, ligava o estado e o
    // passe inteiro (nuvens + sol) era descartado. subD continua servindo so como evidencia de "seco" (dry) acima. Custo: olhando reto pra cima DEBAIXO d'agua as nuvens podem aparecer.
    float hit = ((subA || subC) && !dry) ? 1.0 : 0.0;           // v2.7.1: ceu normal visivel VETA os outros sinais (montanha com neblina azulada nao e agua)
    subNew = hit > 0.5 ? min(subPrev + 0.2, 1.0) : max(subPrev - (dry ? 0.10 : 0.05), 0.0);   // v2.8.5: liga em 3 quadros (era 2), solta 2.5x mais rapido sem sinal   // v2.5.2: sem evidencia de seco solta devagar (~25 quadros); antes 5 quadros sem sinal ja religavam o reflexo
    if (lookDown) subNew = subPrev;                                      // v2.8.1: sem informacao confiavel olhando reto pra baixo: mantem o estado
  }
  oC = vec4(res.y * 0.5 + 0.5, res.z * 0.5 + 0.5, tr, subNew);
}
)GLSL";

// passe de "aprendizado do céu": pontos que espalham a cor dos pixels de céu visíveis numa LUT por elevação
static const char* kSkyVS = R"GLSL(
uniform highp sampler2D uColor;
uniform float uLearnK;   // v2.5.0: aprende a cada N quadros -> peso x N (0 = nao setado = 1)
uniform float uEnvMode;   // 0 = so pixels de ceu (linha 0 da LUT)  1 = qualquer pixel acima do horizonte (linha 1: "ambiente": copa, morros, nuvens...)
out vec4 vC;
void main(){
  int gx = gl_VertexID % 32; int gy = gl_VertexID / 32;
  vec2 f = (vec2(float(gx), float(gy)) + 0.5) / vec2(32.0, 12.0);
  ivec2 px = ivec2(f * uSize);
  float d = texelFetch(uDepth, px, 0).r;
  vec3 up = getUp(); float conf = 1.0;
  vec2 ndc = f * 2.0 - 1.0;
  vec3 dir = normalize(vec3(ndc.x / uP.x, ndc.y / uP.y, -1.0));
  float sinE = dot(dir, up);
  gl_PointSize = 1.0;
  bool env = uEnvMode > 0.5;
  float dist = uAB.y / (d * 2.0 - 1.0 + uAB.x);           // distancia ao pixel (blocos); so vale p/ d < 1
  vC = vec4(texelFetch(uColor, px, 0).rgb, (env ? 0.06 : 0.12) * max(uLearnK, 1.0));
  bool skip = conf < 0.5 || getSub() > 0.15 || sinE < 0.02 || (!env && d < 0.9999) || (env && d < 0.9999 && dist < 2.0);   // env ignora o que esta colado na camera (mao/item)
  if (skip) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
  float e = asin(clamp(sinE, 0.0, 1.0)) / 1.5707963;
  gl_Position = vec4(((e * 63.0 + 0.5) / 64.0) * 2.0 - 1.0, env ? 0.5 : -0.5, 0.0, 1.0);
}
)GLSL";
// v1.8.1: atualiza o probe por direcao com um passe de TELA CHEIA sobre o proprio probe (gather): cada texel (azimute, elevacao)
// calcula sua direcao no mundo, projeta na tela e le a cor com filtro bilinear. Sem splat => sem blocos nem buracos.
// Ignora o que esta fora da tela, atras da camera, colado na camera (mao/item, < 3 blocos) e quando a matriz nao bate com o "pra cima".
static const char* kProbeFS = R"GLSL(
uniform highp sampler2D uColor;
uniform mat3 uR;
uniform float uLearnK;   // v2.5.0
out vec4 oC;
void main(){
  if (getSub() > 0.15) discard;                            // v2.3.0: nao aprende o ceu tingido de debaixo d'agua
  vec2 t = gl_FragCoord.xy / vec2(512.0, 128.0);          // (azimute, elevacao) em 0..1
  float az = (t.x - 0.5) * 6.2831853;
  float el = t.y * 1.5707963;
  float ce = cos(el);
  vec3 dw = vec3(sin(az) * ce, sin(el), cos(az) * ce);    // inverso de az = atan(x, z), el = asin(y)
  vec3 dv = uR * dw;
  if (dv.z > -0.05) discard;
  vec2 uv = vec2(dv.x * uP.x, dv.y * uP.y) / (-dv.z) * 0.5 + 0.5;
  if (uv.x < 0.01 || uv.x > 0.99 || uv.y < 0.01 || uv.y > 0.99) discard;
  if (viewGate(uR * vec3(0.0, 1.0, 0.0), getUp()) < 0.5) discard;
  ivec2 px = ivec2(uv * uSize);
  float d = texelFetch(uDepth, px, 0).r;
  float dist = uAB.y / (d * 2.0 - 1.0 + uAB.x);
  if (d < 0.9999 && dist < 3.0) discard;
  oC = vec4(texture(uColor, uv).rgb, 0.18 * max(uLearnK, 1.0));
}
)GLSL";
// v2.4.0 RASTREADOR DO SOL: passe 1x1 (ping-pong). Acha o sol do vanilla (quadrado branco PURO em pixels de ceu), converte pra direcao no mundo
// (matriz da camera) e guarda o angulo theta no plano do caminho do sol (nascente +X, zenite +Y, giro em torno de Z). Sem o sol na tela o
// angulo avanca pelo relogio (24000 ticks = 1200 s). So aceita observacoes perto do previsto (rejeita a lua); se o previsto nao bate com um
// quadrado branco que continua aparecendo, a confianca cai e ele trava de novo.
static const char* kSunFS = R"GLSL(
uniform highp sampler2D uColor;
uniform sampler2D uSky;
uniform highp sampler2D uSunTex;
uniform mat3 uR;
uniform vec2 uProbeOn;
uniform vec4 uSunT;      // x = dt (s)  y = giro do plano em torno de Y (rad)  z = velocidade (rad/s)
out vec4 oC;
float wrapPi(float a){ return mod(a + 3.14159265, 6.2831853) - 3.14159265; }
void main(){
  vec4 prev = texelFetch(uSunTex, ivec2(0, 0), 0);
  float th = mod(prev.r + uSunT.x * uSunT.z, 6.2831853);
  float conf = prev.g;
  bool valid = uProbeOn.x > 0.5 && viewGate(uR * vec3(0.0, 1.0, 0.0), getUp()) > 0.5 && getSub() < 0.15;
  float lum = dot(texelFetch(uSky, ivec2(61, 0), 0).rgb, vec3(0.2125, 0.7154, 0.0721));
  if (valid && lum > 0.25) {                                  // de dia (a lua tambem e branca; de noite nao procura)
    vec3 acc = vec3(0.0); float n = 0.0;
    for (int j = 0; j < 18; j++) {
      for (int i = 0; i < 32; i++) {
        vec2 f = (vec2(float(i), float(j)) + 0.5) / vec2(32.0, 18.0);
        ivec2 px = ivec2(f * uSize);
        if (texelFetch(uDepth, px, 0).r < 0.9999) continue;   // so ceu
        vec3 c = texelFetch(uColor, px, 0).rgb;
        if (min(c.r, min(c.g, c.b)) < 0.93) continue;         // so branco puro (nuvens e halo sao azulados)
        vec3 vd = normalize(vec3((f.x * 2.0 - 1.0) / uP.x, (f.y * 2.0 - 1.0) / uP.y, -1.0));
        acc += vd * uR; n += 1.0;                             // direcao no mundo
      }
    }
    if (n > 0.5 && length(acc) > 1e-3) {
      vec3 d = normalize(acc);
      float cp = cos(uSunT.y), sp = sin(uSunT.y);
      vec3 dp = vec3(d.x * cp - d.z * sp, d.y, d.x * sp + d.z * cp);   // Ry(-phi): de volta pro plano do caminho
      float tobs = atan(dp.y, dp.x);
      float wr = wrapPi(tobs - th);
      if (abs(dp.z) < 0.45 && dp.y > -0.1) {
        if (conf < 0.25) { th = tobs; conf = min(conf + 0.1, 1.0); }          // ainda nao travado: aceita
        else if (abs(wr) < 0.7) { th = mod(th + wr * 0.12, 6.2831853); conf = min(conf + 0.05, 1.0); }   // perto do previsto: corrige devagar
        else conf = max(conf - 0.03, 0.0);                                    // quadrado branco longe do previsto: provavelmente travou errado
      }
    }
  }
  oC = vec4(th, conf, 0.0, 1.0);
}
)GLSL";
static const char* kSkyFS = R"GLSL(
in vec4 vC;
out vec4 oC;
void main(){ oC = vC; }
)GLSL";

// v1.5.0: pre-passe em MEIA resolucao que tapa os buracos das folhas (alpha test) antes do ray-march.
// Um pixel e "buraco" se >= FR_LEAF_MIN dos 5 vizinhos (lados e cima) em algum anel estao bem mais perto e perto o
// bastante (<= FR_LEAF_FRAC do bloco, medido na escala do vizinho). Ai ele recebe cor+distancia do vizinho mais perto.
// "Baixo" e ignorado de proposito: no chao o vizinho de baixo e sempre mais perto e geraria falso buraco.
static const char* kFillFS = R"GLSL(
uniform highp sampler2D uColor;
uniform vec3 uFillP;   // x=maior buraco (fracao do bloco) y=margem (blocos) z=minimo de vizinhos
out vec4 oC;
float distOf(float d){ return d > 0.9999 ? 1000.0 : uAB.y / (d*2.0 - 1.0 + uAB.x); }
void main(){
  ivec2 sz = ivec2(uSize);
  ivec2 base = min(ivec2(gl_FragCoord.xy) * 2 + 1, sz - 1);
  float z0 = distOf(texelFetch(uDepth, base, 0).r);
  vec3 c0 = texelFetch(uColor, base, 0).rgb;
  vec4 outv = vec4(c0, z0);
  float pxPerBlock = uP.y * uSize.y * 0.5;
  int need = int(uFillP.z + 0.5);
  for (int k = 0; k < 4; k++) {
    float rho = k == 0 ? 4.0 : (k == 1 ? 10.0 : (k == 2 ? 24.0 : 56.0));
    int cnt = 0; float bestZ = 1e9; vec3 bestC = c0;
    for (int j = 0; j < 5; j++) {
      vec2 dir = j == 0 ? vec2(1.0, 0.0) : (j == 1 ? vec2(0.7071, 0.7071) : (j == 2 ? vec2(0.0, 1.0) : (j == 3 ? vec2(-0.7071, 0.7071) : vec2(-1.0, 0.0))));
      ivec2 q = base + ivec2(round(dir * rho));
      if (q.x < 0 || q.y < 0 || q.x >= sz.x || q.y >= sz.y) continue;
      float zc = distOf(texelFetch(uDepth, q, 0).r);
      if (zc < z0 - uFillP.y && rho <= uFillP.x * pxPerBlock / max(zc, 0.1)) {
        cnt++;
        if (zc < bestZ) { bestZ = zc; bestC = texelFetch(uColor, q, 0).rgb; }
      }
    }
    if (cnt >= need) { outv = vec4(bestC, bestZ); break; }
  }
  oC = outv;
}
)GLSL";

// v2.6.1: preenche a LUT do ceu: para cada bin, copia o bin APRENDIDO (alpha > 0.3) mais proximo (empate: o de indice menor), com o mesmo resultado da busca
// que o shader principal fazia por pixel. 64 pixels, a cada passe de aprendizado do ceu.
static const char* kSkyFillFS = R"GLSL(
uniform highp sampler2D uSky;
out vec4 oC;
void main(){
  int b = int(gl_FragCoord.x);
  vec4 t0 = texelFetch(uSky, ivec2(b, 0), 0);
  if (t0.a > 0.3) { oC = t0; return; }
  for (int i = 1; i < 64; i++) {
    int bl = b - i; int bh = b + i;
    if (bl >= 0) { vec4 t = texelFetch(uSky, ivec2(bl, 0), 0); if (t.a > 0.3) { oC = t; return; } }
    if (bh < 64) { vec4 t = texelFetch(uSky, ivec2(bh, 0), 0); if (t.a > 0.3) { oC = t; return; } }
  }
  oC = vec4(0.0);
}
)GLSL";

// v2.5.0 CACHE DA CUPULA DE NUVENS. Desenha as nuvens (blocos ou POM, o mesmo codigo de antes) numa textura 256x256 indexada pela direcao do mundo:
// projecao estereografica do hemisferio de cima (p = dir.xz / (1 + dir.y), disco de raio 1; sem trigonometria na leitura e mais texels perto do horizonte).
// Saida pre-multiplicada (rgb = cor*alpha*0.5, a = alpha) para o filtro bilinear ficar correto. Atualizado em faixas (1/4 por quadro).
static const char* kCloudFS = R"GLSL(
uniform highp sampler2D uSky;
uniform highp sampler2D uNoise;   // 256x256, canal R = voronoi (16 celulas), REPEAT
uniform vec4 uCloudA;             // x = passos POM (0 desliga)  y = densidade  z = escala  w = velocidade
uniform vec4 uCloudB;             // x = brilho  y = tempo (s)  z = opacidade no ceu visivel  w = oitavas maximas
uniform vec2 uCloudSz;            // tamanho do cache (px)
out vec4 oC;
float cHash(float h) { return fract(sin(h) * 43758.5453); }
float cVor(vec2 pos) { return textureLod(uNoise, pos * (1.0 / 16.0), 0.0).r; }
float cFbm(vec2 pos, float pDens, float fTime, int nOct) {
  float sum = 0.0; float sDens = 1.0;
  pos += fTime * 0.001 * uCloudA.w;
  for (int i = 0; i < 4; i++) {
    if (i < nOct) sum += cVor(pos) * sDens * pDens;
    else          sum += 0.42 * sDens * pDens;
    sDens *= 0.5; pos *= 2.5; pos += fTime * 0.05 * uCloudA.w;
  }
  return clamp(1.0 - sum, 0.0, 1.0);
}
vec3 cSatur(vec3 c, float sat) { float lum = dot(c, vec3(0.2125, 0.7154, 0.0721)); return mix(vec3(lum), c, sat); }
// nuvens POM (parallax occlusion mapping). Retorna (cor, alpha); alpha 0 = sem nuvem.
vec4 cCloudsPOM(vec3 nPos, float fTime, vec3 horC, vec3 zenC, vec2 fragCoord) {
  float lodY = nPos.y / 0.06;                                  // menos oitavas perto do horizonte
  int nOct = int(step(1.0, lodY) + step(1.58, lodY) + step(2.5, lodY) + step(3.95, lodY));
  nOct = min(nOct, int(uCloudB.w + 0.5));                      // presets leves limitam as oitavas
  int steps = min(int(uCloudA.x + 0.5), 10);
  if (nOct <= 0 || steps < 1) return vec4(0.0);
  vec2 p0 = (nPos.xz / nPos.y) * uCloudA.z;                    // uv na base da camada de nuvens
  float jit = cHash(fragCoord.x + fragCoord.y * 57.0);
  float invN = 1.0 / float(steps);
  const float K = 0.20;                                        // espessura da camada (paralaxe)
  float tPrev = 0.0, hPrev = 0.0;                              // passo anterior (antes do 1o passo: base vazia)
  float tHit = -1.0, hHit = 0.0;
  for (int i = 0; i < 10; i++) {
    if (i >= steps) break;
    float t = (float(i) + jit) * invN;                         // 0 = base da camada, 1 = topo
    float H = cFbm(p0 * (1.0 + K * t), uCloudA.y, fTime, nOct);
    float d  = H - (1.0 - t);                                  // >= 0: o raio ja esta dentro da nuvem
    if (d >= 0.0) {
      float dPrev = hPrev - (1.0 - tPrev);                     // < 0
      float f = clamp(-dPrev / max(d - dPrev, 1e-4), 0.0, 1.0);// interpolacao linear (POM)
      tHit = mix(tPrev, t, f); hHit = mix(hPrev, H, f);
      break;
    }
    tPrev = t; hPrev = H;
  }
  if (tHit < 0.0) return vec4(0.0);                            // raio atravessou sem tocar nuvem
  vec3 cloDirC = horC * uCloudB.x;
  vec3 cloAmbC = cSatur(zenC, 0.7);
  float thick = smoothstep(0.1, 0.9, hHit);                    // espessura: miolo grosso = barriga escura
  vec3 cc = mix(cloDirC, cloAmbC, 0.15 + 0.7 * thick);
  if (steps >= 5) {                                            // auto-sombra: 1 amostra rumo a "luz" (direcao fixa no espaco da nuvem)
    vec2 uvH = p0 * (1.0 + K * tHit);
    float Hl = cFbm(uvH + vec2(0.083, 0.059) * uCloudA.z, uCloudA.y, fTime, nOct);
    float sh = clamp((Hl - (1.0 - tHit - 0.15)) * 4.0, 0.0, 1.0);
    cc = mix(cc, cloAmbC * 0.8, sh * 0.5);
  }
  float a = smoothstep(0.0, 0.3, hHit) * smoothstep(0.0, 0.5, nPos.y);
  return vec4(cc, a);
}
void main(){
  oC = vec4(0.0);
  vec2 p = (gl_FragCoord.xy / uCloudSz) * 2.0 - 1.0;           // disco unitario
  float r2 = dot(p, p);
  if (r2 >= 0.995) return;                                      // fora do hemisferio
  float yy = (1.0 - r2) / (1.0 + r2);                           // inversa da estereografica
  if (yy <= 0.02) return;                                       // abaixo de ~1 grau: sem nuvem (igual ao corte de antes)
  vec2 xz = p * (2.0 / (1.0 + r2));
  vec3 dir = vec3(xz.x, yy, xz.y);
  vec3 horC = texelFetch(uSky, ivec2(2, 0), 0).rgb;             // cor do ceu perto do horizonte (aprendida)
  vec3 zenC = texelFetch(uSky, ivec2(61, 0), 0).rgb;            // ... e perto do zenite
  vec4 cl = cCloudsPOM(dir, uCloudB.y, horC, zenC, gl_FragCoord.xy);
  oC = vec4(clamp(cl.rgb * cl.a * 0.5, 0.0, 1.0), cl.a);
}
)GLSL";

// v2.7.0 COMPOSICAO: o reflexo foi calculado num alvo de resolucao reduzida (rgb = cor pre-multiplicada, a = opacidade; 0 = sem reflexo). Aqui, em resolucao cheia,
// cada pixel mistura os 4 texels vizinhos do alvo com peso BILINEAR x semelhanca de PROFUNDIDADE (o texel pertence a mesma superficie?) x mesma classe (ceu/nao-ceu; agua/nao-agua),
// e aplica por cima da cor original: cena*(1-a) + rgb. A imagem do jogo fica nitida; so o reflexo tem a resolucao do alvo. Onde os 4 texels estao vazios, descarta (4 leituras).
static const char* kCompFS = R"GLSL(
uniform highp sampler2D uColor;    // copia da cena em resolucao cheia
uniform highp sampler2D uDepth;
uniform highp sampler2D uRTex;     // alvo do reflexo (resolucao reduzida)
uniform vec2 uSize;                // resolucao cheia
uniform vec2 uAB;                  // z de view = -uAB.y / (d*2 - 1 + uAB.x)
uniform vec2 uRTSize;              // resolucao do alvo
uniform vec4 uWater;               // x = reflexo da agua  y = transparencia  z = opacidade estimada do azul
out vec4 oColor;
float waterness(vec3 c){ return smoothstep(0.06, 0.20, c.b - c.r) * smoothstep(-0.06, 0.0, c.b - c.g); }
void main(){
  ivec2 px = ivec2(gl_FragCoord.xy);
  vec2 t = gl_FragCoord.xy / uSize * uRTSize - 0.5;       // coordenada no espaco dos texels do alvo (centro do texel i = i)
  vec2 fl = floor(t); vec2 f = t - fl;
  ivec2 b0 = ivec2(fl); ivec2 rts = ivec2(uRTSize) - ivec2(1);
  vec4 v[4]; float tot = 0.0;
  for (int k = 0; k < 4; k++) {
    v[k] = texelFetch(uRTex, clamp(b0 + ivec2(k & 1, k >> 1), ivec2(0), rts), 0);
    tot += v[k].a + v[k].r + v[k].g + v[k].b;
  }
  if (tot < 0.004) discard;                               // nenhum reflexo por perto: nao toca no pixel
  vec3 c = texelFetch(uColor, px, 0).rgb;
  float d = texelFetch(uDepth, px, 0).r;
  bool sky = d > 0.9999;
  float z = sky ? 0.0 : uAB.y / (d * 2.0 - 1.0 + uAB.x);
  bool isW = !sky && uWater.x > 0.0 && waterness(c) > 0.35;
  vec4 acc = vec4(0.0); float wsum = 0.0; vec4 bestV = vec4(0.0); float bestE = 1.0e9;
  for (int k = 0; k < 4; k++) {
    ivec2 q = clamp(b0 + ivec2(k & 1, k >> 1), ivec2(0), rts);
    ivec2 sp = min(ivec2((vec2(q) + 0.5) / uRTSize * uSize), ivec2(uSize) - ivec2(1));   // pixel da cena que gerou este texel (igual ao do passe principal)
    float ds = texelFetch(uDepth, sp, 0).r;
    if ((ds > 0.9999) != sky) continue;                   // ceu so mistura com ceu
    float rel = 0.0; float wcls = 1.0;
    if (!sky) {
      float zs = uAB.y / (ds * 2.0 - 1.0 + uAB.x);
      rel = abs(zs - z) / max(z, 0.5);
      if (uWater.x > 0.0) wcls = ((waterness(texelFetch(uColor, sp, 0).rgb) > 0.35) == isW) ? 1.0 : 0.15;
    }
    float bw = mix(1.0 - f.x, f.x, float(k & 1)) * mix(1.0 - f.y, f.y, float(k >> 1));
    float w = bw * wcls * exp(-60.0 * rel * rel);
    acc += v[k] * w; wsum += w;
    float e = rel + (wcls < 1.0 ? 10.0 : 0.0);
    if (e < bestE) { bestE = e; bestV = v[k]; }
  }
  vec4 r = vec4(0.0);
  if (wsum > 0.02) r = acc / wsum;
  else if (bestE < 0.45) r = bestV;                       // nenhum texel muito parecido: usa o mais proximo em profundidade
  else discard;                                           // nenhum texel da mesma superficie/classe (ex.: poste de 1 px, ceu cercado de folhas): nao pinta o reflexo do vizinho
  if (r.a < 0.002 && (r.r + r.g + r.b) < 0.002) discard;
  vec3 base = c;
  if (isW && uWater.y > 0.0) {                            // agua transparente (mesma conta do passe principal, agora com a cor em resolucao cheia)
    float wa = clamp(uWater.z, 0.0, 0.9);
    vec3 S = (base - wa * vec3(0.25, 0.46, 0.89)) / (1.0 - wa);
    S = clamp(max(S, base * 0.35), 0.0, 1.0);
    base = mix(base, S, uWater.y);
  }
  oColor = vec4(frSanB(base * (1.0 - r.a) + r.rgb, c), 1.0);
}
)GLSL";

// v2.8.0 EVIDENCIA DE DIMENSAO: passe 2x1 (RGBA8). Grade 8x6 sobre a tela, so pixels de ceu (profundidade ~1).
//  pixel 0: r = n. de amostras de ceu ABAIXO do horizonte (el < -0.10: vazio do End)/48   g = n. de amostras de ceu ACIMA do horizonte (el > 0.05)/48
//           b = luminancia media do ceu acima do horizonte   a = 1 se o rastreador do sol esta travado E preve sol alto (dia)
//  pixel 1: rgb = cor media de TODOS os pixels de ceu (fog do Nether)   a = n. de amostras de ceu/48
static const char* kEvFS = R"GLSL(
uniform highp sampler2D uColor;
uniform highp sampler2D uSunTex;
out vec4 oC;
void main(){
  if (getSub() > 0.15) { oC = vec4(0.0); return; }
  vec3 up = getUp();
  float nBelow = 0.0, nAbove = 0.0, nSky = 0.0, lumA = 0.0;
  vec3 colAll = vec3(0.0);
  for (int k = 0; k < 48; k++) {
    vec2 f = vec2((float(k % 8) + 0.5) / 8.0, (float(k / 8) + 0.5) / 6.0);
    ivec2 px = ivec2(f * uSize);
    if (texelFetch(uDepth, px, 0).r <= 0.9999) continue;
    vec3 c = clamp(texelFetch(uColor, px, 0).rgb, 0.0, 1.0);
    vec3 vd = normalize(vec3((f.x * 2.0 - 1.0) / uP.x, (f.y * 2.0 - 1.0) / uP.y, -1.0));
    float el = dot(vd, up);
    nSky += 1.0; colAll += c;
    if (el < -0.10) nBelow += 1.0;
    else if (el > 0.05) { nAbove += 1.0; lumA += dot(c, vec3(0.2125, 0.7154, 0.0721)); }
  }
  vec4 st = texelFetch(uSunTex, ivec2(0, 0), 0);
  float dayPred = (st.g > 0.3 && sin(st.r) > 0.25) ? 1.0 : 0.0;
  if (gl_FragCoord.x < 1.0) oC = vec4(nBelow / 48.0, nAbove / 48.0, nAbove > 0.5 ? lumA / nAbove : 0.0, dayPred);
  else oC = vec4(nSky > 0.5 ? colAll / nSky : vec3(0.0), nSky / 48.0);
}
)GLSL";

// v2.11.1 EVIDENCIA DE CHUVA: alvo 24x12 (RGBA8). Cada fragmento sorteia 48 pixels no seu bloco da tela (semente muda a cada rodada). r = acertos (tracos finos) g = amostras validas (ceu)
static const char* kRnFS = R"GLSL(
uniform highp sampler2D uColor;
uniform float uRnSeed;
out vec4 oC;
float rh(vec2 p){ p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float rl(ivec2 q){ return dot(texelFetch(uColor, q, 0).rgb, vec3(0.2125, 0.7154, 0.0721)); }
bool rsky(ivec2 q){ return texelFetch(uDepth, q, 0).r > 0.9999; }
// contraste de traco fino: centro difere dos DOIS lados no mesmo sentido (mais escuro ou mais claro)
float rsc(float c, float a, float b){ return max(min(a, b) - c, c - max(a, b)); }
float rstreak(vec2 p, vec2 prp){
  return rsc(rl(ivec2(p + 0.5)), rl(ivec2(p + prp * 3.0 + 0.5)), rl(ivec2(p - prp * 3.0 + 0.5)));
}
void main(){
  if (getSub() > 0.15) { oC = vec4(0.0); return; }
  vec3 up = getUp();
  ivec2 sz = ivec2(uSize);
  vec2 cell = uSize / vec2(24.0, 12.0);
  vec2 org = floor(gl_FragCoord.xy) * cell;
  float tested = 0.0; float hits = 0.0;
  for (int k = 0; k < 48; k++) {
    vec2 r = vec2(rh(gl_FragCoord.xy + vec2(float(k) * 1.7, uRnSeed)), rh(gl_FragCoord.yx + vec2(float(k) * 2.3 + 5.1, uRnSeed * 1.31)));
    ivec2 pi = clamp(ivec2(org + r * cell), ivec2(9), sz - ivec2(10));
    if (!rsky(pi)) continue;
    vec2 p = vec2(pi);
    vec2 f = (p + 0.5) / uSize;
    vec3 vd = normalize(vec3((f.x * 2.0 - 1.0) / uP.x, (f.y * 2.0 - 1.0) / uP.y, -1.0));
    // direcao do traco na tela = vertical do mundo projetada neste pixel (derivada da projecao ao mover ao longo de 'up')
    vec2 D = vec2(uP.x * (-up.x * vd.z + vd.x * up.z), uP.y * (-up.y * vd.z + vd.y * up.z)) * (0.5 * uSize);
    float dl = length(D);
    if (dl < 1e-6) continue;
    vec2 dir = D / dl; vec2 prp = vec2(-dir.y, dir.x);
    if (!rsky(ivec2(p + prp * 3.0 + 0.5)) || !rsky(ivec2(p - prp * 3.0 + 0.5))) continue;   // lados tambem precisam ser ceu (borda de arvore/bloco nao conta)
    tested += 1.0;
    const float T = 0.045;
    if (rstreak(p, prp) < T) continue;
    float c1 = rstreak(p + dir * 3.0, prp); float c2 = rstreak(p - dir * 3.0, prp);
    if (c1 < 0.6 * T || c2 < 0.6 * T) continue;                                              // continua dos dois lados ao longo do traco (descarta pontinhos)
    hits += 1.0;
  }
  oC = vec4(hits / 255.0, tested / 255.0, 0.0, 1.0);
}
)GLSL";

// v2.11.2 NEBULOSA ASSADA: desenha spaceSky() uma vez numa textura equirretangular (u = azimute, v = elevacao; mesmo mapeamento do spaceNeb() no FS principal)
static const char* kSpBakeFS = R"GLSL(
out vec4 oC;
void main(){
  vec2 uv = gl_FragCoord.xy / vec2(1024.0, 512.0);
  float az = (uv.x - 0.5) * 6.2831853; float el = (uv.y - 0.5) * 3.14159265;
  float ce = cos(el);
  vec3 d = vec3(sin(az) * ce, sin(el), cos(az) * ce);
  oC = vec4(clamp(spaceSky(d, 0.0), 0.0, 1.0), 1.0);
}
)GLSL";

static GLuint compile(GLenum type, const char* a, const char* b, const char* c) {
    const char* srcs[3] = { a, b, c };
    GLuint s = glCreateShader(type);
    glShaderSource(s, 3, srcs, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, nullptr, log); LOGI("shader falhou: %s", log); glDeleteShader(s); return 0; }
    return s;
}
static GLuint linkProg(GLuint vs, GLuint fs) {
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[1024]; glGetProgramInfoLog(p, sizeof log, nullptr, log); LOGI("link falhou: %s", log); return 0; }
    return p;
}
static void getLocs(GLuint p, Locs& l) {
    l.color = glGetUniformLocation(p, "uColor"); l.depth = glGetUniformLocation(p, "uDepth");
    l.size = glGetUniformLocation(p, "uSize");   l.p = glGetUniformLocation(p, "uP");
    l.ab = glGetUniformLocation(p, "uAB");       l.params = glGetUniformLocation(p, "uParams");
    l.params2 = glGetUniformLocation(p, "uParams2"); l.params3 = glGetUniformLocation(p, "uParams3");
    l.envMode = glGetUniformLocation(p, "uEnvMode"); l.leafT = glGetUniformLocation(p, "uLeafT"); l.fill = glGetUniformLocation(p, "uFill"); l.fillP = glGetUniformLocation(p, "uFillP"); l.fillOn = glGetUniformLocation(p, "uFillOn");
    l.sky = glGetUniformLocation(p, "uSky"); l.upTex = glGetUniformLocation(p, "uUpTex");
    l.probe = glGetUniformLocation(p, "uProbe"); l.rot = glGetUniformLocation(p, "uR"); l.probeOn = glGetUniformLocation(p, "uProbeOn"); l.fresPow = glGetUniformLocation(p, "uFresPow"); l.noise = glGetUniformLocation(p, "uNoise"); l.cloudA = glGetUniformLocation(p, "uCloudA"); l.cloudB = glGetUniformLocation(p, "uCloudB"); l.water = glGetUniformLocation(p, "uWater"); l.cloudStyle = glGetUniformLocation(p, "uCloudStyle");
    l.sun = glGetUniformLocation(p, "uSun"); l.sun2 = glGetUniformLocation(p, "uSun2"); l.subMode = glGetUniformLocation(p, "uSubMode");
    l.cloudTex = glGetUniformLocation(p, "uCloudTex"); l.cloudTexO = glGetUniformLocation(p, "uCloudTexO"); l.cloudMix = glGetUniformLocation(p, "uCloudMix"); l.cloudSz = glGetUniformLocation(p, "uCloudSz"); l.learnK = glGetUniformLocation(p, "uLearnK");
    l.skyFill = glGetUniformLocation(p, "uSkyFill"); l.cloudAge = glGetUniformLocation(p, "uCloudAge"); l.cloudW = glGetUniformLocation(p, "uCloudW");
    l.sunTex = glGetUniformLocation(p, "uSunTex"); l.sunT = glGetUniformLocation(p, "uSunT"); l.sunAxis = glGetUniformLocation(p, "uSunAxis");
    l.rtMode = glGetUniformLocation(p, "uRT"); l.rtex = glGetUniformLocation(p, "uRTex"); l.rtSize = glGetUniformLocation(p, "uRTSize"); l.maxDist = glGetUniformLocation(p, "uMaxDist"); l.dim = glGetUniformLocation(p, "uDim"); l.bh = glGetUniformLocation(p, "uBH"); l.endU = glGetUniformLocation(p, "uEnd");
    l.godU = glGetUniformLocation(p, "uGodU"); l.godTex = glGetUniformLocation(p, "uGodTex"); l.spaceTex = glGetUniformLocation(p, "uSpaceTex"); l.rainU = glGetUniformLocation(p, "uRainU"); l.starA = glGetUniformLocation(p, "uStarA"); l.starB = glGetUniformLocation(p, "uStarB"); l.starC = glGetUniformLocation(p, "uStarC"); l.starD = glGetUniformLocation(p, "uStarD");   // v2.10.0
}

// chamar DEPOIS de saveState (mexe em binds de textura)
static void ensureGL() {
    if (g_prog) return;
    const std::string fsSp = std::string(kSpaceFns) + kFS;   // v2.11.2: funcoes de hash/nebulosa antes do FS principal (o mesmo codigo assa a textura)
    GLuint p  = linkProg(compile(GL_VERTEX_SHADER, kHdr, kCommon, kVS), compile(GL_FRAGMENT_SHADER, kHdrProbe, kCommon, fsSp.c_str()));
    g_probeOK = (p != 0);
    if (!p) {
        LOGI("probe: shader principal falhou COM o probe; recompilando sem ele");
        p = linkProg(compile(GL_VERTEX_SHADER, kHdr, kCommon, kVS), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, fsSp.c_str()));
    }
    GLuint sp = linkProg(compile(GL_VERTEX_SHADER, kHdr, kCommon, kSkyVS), compile(GL_FRAGMENT_SHADER, kHdr, kSkyFS, ""));
    GLuint up = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kUpFS));
    if (!p || !sp || !up) { g_prog = 0xFFFFFFFF; return; }
    g_prog = p; g_skyProg = sp; g_upProg = up; g_upTickLoc = glGetUniformLocation(up, "uTick");
    getLocs(p, L); getLocs(sp, LS); getLocs(up, LU);
    if (g_probeOK) {
        g_probeProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kProbeFS));
        if (g_probeProg) getLocs(g_probeProg, LP); else { g_probeOK = false; LOGI("probe indisponivel (shader de atualizacao)"); }
    }
    if (g_probeOK) {   // v2.4.0: rastreador do sol (precisa de RGBA16F renderavel; se nao der, o sol fica na direcao fixa do menu)
        g_sunProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kSunFS));
        if (g_sunProg) {
            getLocs(g_sunProg, LT);
            glGenTextures(2, g_sunTex); glGenFramebuffers(2, g_sunFbo);
            float z4[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; bool ok = true;
            for (int k = 0; k < 2; k++) {
                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_sunTex[k]);
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, 1, 1);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, z4);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_sunFbo[k]);
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_sunTex[k], 0);
                if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) ok = false;
            }
            g_sunTrkOK = ok;
            LOGI("rastreador do sol: %s", ok ? "ok" : "desligado (FBO RGBA16F incompleto)");
        } else LOGI("rastreador do sol indisponivel (shader)");
    }
    g_fillProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kFillFS));   // se falhar, so desliga o preenchimento
    if (g_fillProg) getLocs(g_fillProg, LF); else LOGI("pre-passe de folhas indisponivel (shader)");
    glGenFramebuffers(1, &g_fillFbo);
    glGenVertexArrays(1, &g_vao); glGenFramebuffers(1, &g_copyFbo); glGenFramebuffers(1, &g_outFbo); glGenFramebuffers(1, &g_skyFbo);
    glGenSamplers(1, &g_sampNear); glGenSamplers(1, &g_sampLin);
    glSamplerParameteri(g_sampNear, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glSamplerParameteri(g_sampNear, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(g_sampLin,  GL_TEXTURE_MIN_FILTER, GL_LINEAR);  glSamplerParameteri(g_sampLin,  GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (GLuint s : {g_sampNear, g_sampLin}) {
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(s, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    }
    // LUT do céu: começa com um azul padrão e confiança (alpha) 0; vai sendo aprendida dos pixels de céu
    unsigned char lut[SKY_BINS * 8];
    for (int i = 0; i < SKY_BINS; i++) {
        float t = (float)i / (SKY_BINS - 1);
        lut[i*4+0] = (unsigned char)((0.62f + (0.42f - 0.62f) * t) * 255.f);
        lut[i*4+1] = (unsigned char)((0.78f + (0.60f - 0.78f) * t) * 255.f);
        lut[i*4+2] = 255; lut[i*4+3] = 0;
    }
    memcpy(lut + SKY_BINS * 4, lut, SKY_BINS * 4);   // linha 1 (ambiente) comeca igual, confianca 0
    glGenTextures(1, &g_skyTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_skyTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SKY_BINS, 2);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SKY_BINS, 2, GL_RGBA, GL_UNSIGNED_BYTE, lut);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_skyFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_skyTex, 0);
    // estado do "pra cima": 2 texturas 1x1 (ping-pong), começa em (0,1,0)
    unsigned char upv[4] = { 255, 128, 0, 0 };   // A = camera submersa (0)
    glGenTextures(2, g_upTex); glGenFramebuffers(2, g_upFbo);
    for (int k = 0; k < 2; k++) {
        glBindTexture(GL_TEXTURE_2D, g_upTex[k]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, upv);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_upFbo[k]);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_upTex[k], 0);
    }
    if (g_probeOK) {
        // probe por direcao (512x128): comeca azul neutro com confianca (alpha) 0; vai sendo aprendido do que a tela mostra acima do horizonte
        static unsigned char pr[PROBE_W * PROBE_H * 4];
        for (int i = 0; i < PROBE_W * PROBE_H; i++) { pr[i*4+0] = 150; pr[i*4+1] = 190; pr[i*4+2] = 255; pr[i*4+3] = 0; }
        glGenTextures(1, &g_probeTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_probeTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, PROBE_W, PROBE_H);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PROBE_W, PROBE_H, GL_RGBA, GL_UNSIGNED_BYTE, pr);
        glGenFramebuffers(1, &g_probeFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_probeFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_probeTex, 0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { g_probeOK = false; LOGI("probe desligado: FBO incompleto"); }
        glGenSamplers(1, &g_sampWrap);
        glSamplerParameteri(g_sampWrap, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glSamplerParameteri(g_sampWrap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(g_sampWrap, GL_TEXTURE_WRAP_S, GL_REPEAT);     glSamplerParameteri(g_sampWrap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    {
    // v1.8.2: textura de ruido das nuvens (R8 256x256, REPEAT nos dois eixos)
    static unsigned char nz[256 * 256];
    if (b64decode(kCloudNoiseB64, nz, sizeof nz)) {
        glGenTextures(1, &g_noiseTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_noiseTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, 256, 256);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RED, GL_UNSIGNED_BYTE, nz);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);                 // devolve o padrao do GL (o jogo pode depender dele)
        glGenSamplers(1, &g_sampRep);
        glSamplerParameteri(g_sampRep, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glSamplerParameteri(g_sampRep, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(g_sampRep, GL_TEXTURE_WRAP_S, GL_REPEAT);     glSamplerParameteri(g_sampRep, GL_TEXTURE_WRAP_T, GL_REPEAT);
    } else LOGI("textura de ruido das nuvens: base64 invalido, nuvens desligadas");
    }
    {   // v2.5.0: cache da cupula de nuvens
    {   // v2.6.1: LUT do ceu preenchida (64x1)
        g_skyFillProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kSkyFillFS, ""));
        if (g_skyFillProg) {
            g_skyFillLoc = glGetUniformLocation(g_skyFillProg, "uSky");
            unsigned char z[SKY_BINS * 4] = {};
            glGenTextures(1, &g_skyFillTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_skyFillTex);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SKY_BINS, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SKY_BINS, 1, GL_RGBA, GL_UNSIGNED_BYTE, z);
            glGenFramebuffers(1, &g_skyFillFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_skyFillFbo);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_skyFillTex, 0);
            g_skyFillOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
            if (!g_skyFillOK) LOGI("LUT do ceu preenchida: FBO incompleto (reflexo usa so o bin interpolado)");
        } else LOGI("LUT do ceu preenchida: shader falhou");
    }
    g_cloudProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCloudFS, ""));
    if (g_cloudProg && g_noiseTex) {
        getLocs(g_cloudProg, LC);
        glGenTextures(1, &g_cloudTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_cloudTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, CLOUD_TEX, CLOUD_TEX);
        glGenFramebuffers(1, &g_cloudFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_cloudTex, 0);
        g_cloudOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        if (!g_cloudOK) LOGI("cache de nuvens: FBO incompleto, nuvens desligadas");
        if (g_cloudOK) {   // v2.8.1: segundo buffer (TRAS). Se falhar, as nuvens ficam desligadas (nao ha como evitar as emendas sem ele)
            glGenTextures(1, &g_cloudTex2); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_cloudTex2);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, CLOUD_TEX, CLOUD_TEX);
            glGenFramebuffers(1, &g_cloudFbo2); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFbo2);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_cloudTex2, 0);
            g_cloudOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
            if (!g_cloudOK) LOGI("cache de nuvens: 2o buffer incompleto, nuvens desligadas");
        }
        if (g_cloudOK) {   // v2.8.2: 3o buffer (geracao anterior, p/ a mistura suave)
            glGenTextures(1, &g_cloudTexO); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_cloudTexO);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, CLOUD_TEX, CLOUD_TEX);
            glGenFramebuffers(1, &g_cloudFboO); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFboO);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_cloudTexO, 0);
            g_cloudOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
            if (!g_cloudOK) LOGI("cache de nuvens: 3o buffer incompleto, nuvens desligadas");
        }
        g_cloudDirty = true;
    } else LOGI("cache de nuvens indisponivel (shader=%u ruido=%u): nuvens desligadas", g_cloudProg, g_noiseTex);
}
g_compProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCompFS, ""));   // v2.7.0: se falhar, fica sempre em resolucao cheia
if (g_compProg) getLocs(g_compProg, LK); else LOGI("composicao do reflexo indisponivel (shader): resolucao cheia");
{   // v2.8.0: passe de evidencia de dimensao (se falhar, so a deteccao por tela de carregamento continua valendo)
    g_evProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kEvFS));
    if (g_evProg) {
        getLocs(g_evProg, LE);
        glGenTextures(1, &g_evTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_evTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 1);
        glGenFramebuffers(1, &g_evFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_evFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_evTex, 0);
        g_evOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        if (g_evOK) {
            GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
            glGenBuffers(1, &g_evPbo); glBindBuffer(GL_PIXEL_PACK_BUFFER, g_evPbo);
            glBufferData(GL_PIXEL_PACK_BUFFER, 8, nullptr, GL_STREAM_READ);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
        } else LOGI("dim: evidencia desligada (FBO 2x1 incompleto)");
    } else LOGI("dim: evidencia indisponivel (shader); so a deteccao por tela de carregamento");
}
{   // v2.11.1: evidencia de chuva
    g_rnProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kCommon, kRnFS));
    if (g_rnProg) {
        getLocs(g_rnProg, LR); g_rnSeedLoc = glGetUniformLocation(g_rnProg, "uRnSeed");
        glGenTextures(1, &g_rnTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_rnTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, RN_W, RN_H);
        glGenFramebuffers(1, &g_rnFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_rnFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_rnTex, 0);
        g_rnOK = (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        if (g_rnOK) {
            GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
            glGenBuffers(1, &g_rnPbo); glBindBuffer(GL_PIXEL_PACK_BUFFER, g_rnPbo);
            glBufferData(GL_PIXEL_PACK_BUFFER, RN_W * RN_H * 4, nullptr, GL_STREAM_READ);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
        } else LOGI("chuva: evidencia desligada (FBO %dx%d incompleto)", RN_W, RN_H);
    } else LOGI("chuva: evidencia indisponivel (shader); use rain_splash = 2 para forcar");
}
LOGI("programa de reflexo pronto (v2.8.12) probe=%d cache_nuvens=%d meia_res=%d evidencia_dim=%d", (int)g_probeOK, (int)g_cloudOK, (int)(g_compProg != 0), (int)g_evOK);
}

static void setEnabled(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }

static const int FR_SAVE_UNITS = 16;   // v2.12.4: as unidades 11 (nebulosa) e 12 (god rays) ficavam FORA do save/restore e vazavam o bind/sampler pro jogo (terreno preto)
struct Saved { GLint prog, vao, drawFbo, readFbo, vp[4], scb[4], act, tb[FR_SAVE_UNITS], sb[FR_SAVE_UNITS], bf[4], be[2]; GLboolean cm[4], blend, dt, cull, sc, st; };
static void saveState(Saved& s) {
    s.blend = glIsEnabled(GL_BLEND); s.dt = glIsEnabled(GL_DEPTH_TEST); s.cull = glIsEnabled(GL_CULL_FACE);
    s.sc = glIsEnabled(GL_SCISSOR_TEST); s.st = glIsEnabled(GL_STENCIL_TEST);
    glGetIntegerv(GL_CURRENT_PROGRAM, &s.prog); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s.vao);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s.drawFbo); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &s.readFbo);
    glGetIntegerv(GL_VIEWPORT, s.vp); glGetIntegerv(GL_ACTIVE_TEXTURE, &s.act); glGetBooleanv(GL_COLOR_WRITEMASK, s.cm);
    glGetIntegerv(GL_BLEND_SRC_RGB, &s.bf[0]); glGetIntegerv(GL_BLEND_DST_RGB, &s.bf[1]);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &s.bf[2]); glGetIntegerv(GL_BLEND_DST_ALPHA, &s.bf[3]);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &s.be[0]); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &s.be[1]);
    glGetIntegerv(GL_SCISSOR_BOX, s.scb);   // v2.12.4: spaceBakeStep muda o glScissor
    for (int u = 0; u < FR_SAVE_UNITS; u++) {
        glActiveTexture(GL_TEXTURE0 + u);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &s.tb[u]); glGetIntegerv(GL_SAMPLER_BINDING, &s.sb[u]);
    }
}
static void restoreState(const Saved& s) {
    for (int u = FR_SAVE_UNITS - 1; u >= 0; u--) {
        glActiveTexture(GL_TEXTURE0 + u); glBindTexture(GL_TEXTURE_2D, s.tb[u]); glBindSampler(u, s.sb[u]);
    }
    glActiveTexture(s.act);
    glScissor(s.scb[0], s.scb[1], s.scb[2], s.scb[3]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s.readFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s.drawFbo);
    glUseProgram(s.prog); glBindVertexArray(s.vao); glViewport(s.vp[0], s.vp[1], s.vp[2], s.vp[3]);
    glColorMask(s.cm[0], s.cm[1], s.cm[2], s.cm[3]);
    glBlendFuncSeparate(s.bf[0], s.bf[1], s.bf[2], s.bf[3]); glBlendEquationSeparate(s.be[0], s.be[1]);
    setEnabled(GL_BLEND, s.blend); setEnabled(GL_DEPTH_TEST, s.dt); setEnabled(GL_CULL_FACE, s.cull);
    setEnabled(GL_SCISSOR_TEST, s.sc); setEnabled(GL_STENCIL_TEST, s.st);
}

static void ensureColorCopy(GLint w, GLint h, GLint fmt) {
    if (g_copyTex && g_copyW == w && g_copyH == h && g_copyFmt == fmt) return;
    if (g_copyTex) glDeleteTextures(1, &g_copyTex);
    glGenTextures(1, &g_copyTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_copyTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h);
    g_copyW = w; g_copyH = h; g_copyFmt = fmt;
}

static void setCommonUniforms(const Locs& l, GLint w, GLint h) {
    float P0 = g_haveProj ? g_P0 : 1.0f / std::tan(FR_FALLBACK_FOV * 0.5f * 3.14159265f / 180.0f) / ((float)w / (float)h);
    float P1 = g_haveProj ? g_P1 : 1.0f / std::tan(FR_FALLBACK_FOV * 0.5f * 3.14159265f / 180.0f);
    float A  = g_haveProj ? g_A : -(FR_FAR + FR_NEAR) / (FR_FAR - FR_NEAR);
    float B  = g_haveProj ? g_B : -2.0f * FR_FAR * FR_NEAR / (FR_FAR - FR_NEAR);
    glUniform1i(l.color, 0); glUniform1i(l.depth, 1);
    glUniform2f(l.size, (float)w, (float)h); glUniform2f(l.p, P0, P1); glUniform2f(l.ab, A, B);
}
static void bindInputs(GLuint depthTex) {
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_copyTex); glBindSampler(0, g_sampLin);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, depthTex);  glBindSampler(1, g_sampNear);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, g_skyTex);  glBindSampler(2, g_sampLin);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, g_upTex[g_upIdx]); glBindSampler(3, g_sampNear);
}

// estima o "pra cima" deste frame (lê o estado anterior, escreve o novo, e troca)
static void updateUp(GLint w, GLint h, GLuint depthTex) {
    glUseProgram(g_upProg); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    setCommonUniforms(LU, w, h);
    glUniform1i(LU.upTex, 3);
    if (LU.rot >= 0) glUniformMatrix3fv(LU.rot, 1, GL_TRUE, g_R);
    if (LU.probeOn >= 0) glUniform2f(LU.probeOn, g_haveView ? 1.0f : 0.0f, 0.0f);
    if (LU.subMode >= 0) glUniform1f(LU.subMode, (float)FR_SUB_MODE);
    if (LU.sky >= 0) glUniform1i(LU.sky, 2);
    if (g_upTickLoc >= 0) glUniform1i(g_upTickLoc, g_frame);
    int cur = 1 - g_upIdx;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_upFbo[cur]);
    glViewport(0, 0, 1, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    g_upIdx = cur;
}

// aprende a cor do céu por elevação a partir dos pixels de céu visíveis neste frame
static void updateSky(GLint w, GLint h, GLuint depthTex, float learnK) {
    glUseProgram(g_skyProg); glBindVertexArray(g_vao);
    if (LS.learnK >= 0) glUniform1f(LS.learnK, learnK);
    bindInputs(depthTex);
    setCommonUniforms(LS, w, h); glUniform1i(LS.upTex, 3);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_skyFbo);
    glViewport(0, 0, SKY_BINS, 2);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glUniform1f(LS.envMode, 0.0f); glDrawArrays(GL_POINTS, 0, SKY_GX * SKY_GY);   // linha 0: ceu
    glUniform1f(LS.envMode, 1.0f); glDrawArrays(GL_POINTS, 0, SKY_GX * SKY_GY);   // linha 1: ambiente
    glDisable(GL_BLEND);
}

// v2.6.1: refaz a LUT preenchida a partir da LUT aprendida (so o ceu, linha 0)
static void updateSkyFill() {
    if (!g_skyFillOK || !g_skyFillProg) return;
    glUseProgram(g_skyFillProg); glBindVertexArray(g_vao);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, g_skyTex); glBindSampler(2, g_sampNear);
    if (g_skyFillLoc >= 0) glUniform1i(g_skyFillLoc, 2);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_skyFillFbo);
    glViewport(0, 0, SKY_BINS, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// v1.8.0: aprende o ambiente por DIRECAO do mundo (precisa da rotacao da camera)
static void updateProbe(GLint w, GLint h, GLuint depthTex, float learnK) {
    if (!g_probeOK || !g_probeProg || !g_haveView || FR_PROBE_MIX <= 0.0f) return;
    glUseProgram(g_probeProg); glBindVertexArray(g_vao);
    if (LP.learnK >= 0) glUniform1f(LP.learnK, learnK);
    bindInputs(depthTex);
    setCommonUniforms(LP, w, h); glUniform1i(LP.upTex, 3);
    if (LP.rot >= 0) glUniformMatrix3fv(LP.rot, 1, GL_TRUE, g_R);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_probeFbo);
    glViewport(0, 0, PROBE_W, PROBE_H);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
}

// v2.4.0: atualiza o rastreador do sol (le o estado anterior, escreve o novo, troca)
static void updateSunTrack(GLint w, GLint h, GLuint depthTex) {
    if (!g_sunTrkOK || !g_sunProg || !g_haveView || !FR_SUN_FOLLOW || FR_SUN_BRIGHT <= 0.0f) return;
    timespec tn; clock_gettime(CLOCK_MONOTONIC, &tn);
    double now = tn.tv_sec + tn.tv_nsec * 1e-9;
    float dt = g_sunLast < 0.0 ? 0.0f : (float)std::min(now - g_sunLast, g_sunCatchUp ? 900.0 : 0.5);   // v2.8.0: depois de um carregamento o relogio do mundo continuou rodando
    g_sunCatchUp = false;
    g_sunLast = now;
    glUseProgram(g_sunProg); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    setCommonUniforms(LT, w, h);
    glUniform1i(LT.upTex, 3); glUniform1i(LT.sky, 2);
    if (LT.rot >= 0) glUniformMatrix3fv(LT.rot, 1, GL_TRUE, g_R);
    if (LT.probeOn >= 0) glUniform2f(LT.probeOn, 1.0f, 0.0f);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, g_sunTex[g_sunIdx]); glBindSampler(7, g_sampNear);
    if (LT.sunTex >= 0) glUniform1i(LT.sunTex, 7);
    if (LT.sunT >= 0) glUniform4f(LT.sunT, dt, FR_SUN_AXIS, 6.2831853f / 1200.0f, 0.0f);
    int cur = 1 - g_sunIdx;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_sunFbo[cur]);
    glViewport(0, 0, 1, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    g_sunIdx = cur;
}

// pre-passe de preenchimento de folhas (meia resolucao, RGBA16F: rgb=cor, a=distancia). Retorna false se indisponivel.
static bool updateFill(GLint w, GLint h, GLuint depthTex) {
    if (FR_WATER_ONLY || !FR_LEAF_FILL || !g_fillProg || g_fillState < 0) return false;   // v2.14.0: so agua = sem pre-passe de folhas
    GLint W = (w + 1) / 2, H = (h + 1) / 2;
    if (!g_fillTex || g_fillW != W || g_fillH != H) {
        if (g_fillTex) glDeleteTextures(1, &g_fillTex);
        glGenTextures(1, &g_fillTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_fillTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, W, H);
        g_fillW = W; g_fillH = H;
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fillFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_fillTex, 0);
        GLenum st = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE) { LOGI("pre-passe de folhas desligado: FBO RGBA16F incompleto (0x%x)", st); g_fillState = -1; return false; }
        g_fillState = 1; LOGI("pre-passe de folhas ok (%dx%d)", W, H);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fillFbo);
    glUseProgram(g_fillProg); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    setCommonUniforms(LF, w, h);
    glUniform3f(LF.fillP, FR_LEAF_FRAC, FR_LEAF_MARGIN, (float)FR_LEAF_MIN);
    glViewport(0, 0, W, H);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    return true;
}

// v2.5.0: atualiza o cache da cupula de nuvens em FAIXAS (1/4 da textura por quadro; tudo de uma vez quando o menu muda algo).
// O viewport da faixa recorta o triangulo grande exatamente na faixa e gl_FragCoord continua em coordenadas da textura inteira.
static float cloudTimeSec() {
    timespec tn; clock_gettime(CLOCK_MONOTONIC, &tn);
    double now = tn.tv_sec + tn.tv_nsec * 1e-9;
    if (g_t0 < 0.0) g_t0 = now;
    return (float)(now - g_t0);
}
// v2.6.0/2.6.1 CULLING + AGENDAMENTO do cache de nuvens (cache 1024x1024 = 8x8 ladrilhos de 128x128):
//  1. Cada ladrilho guarda o instante do ultimo desenho. So e' refeito quando "vence": 2 s nos blocos (o vento e' compensado na leitura, ver cloudAt) e
//     0,14 s no POM (ele evolui por oitava, nao da pra compensar). Quadros sem ladrilho vencido NAO trocam de FBO.
//  2. CULLING (2 eixos): dos vencidos, so os que caem dentro do campo de visao da camera (com folga) ou do campo refletido no plano horizontal
//     (agua/chao) sao refeitos. Os outros ficam parados (nunca em branco: o 1o desenho e' completo) e sao refeitos assim que entram na folga.
//     Ladrilho com mais de 4 s e' refeito sempre.
//  3. Teto de ladrilhos por quadro (6 nos blocos, 2 no POM = o mesmo numero de pixels por quadro que a v2.5.x gastava a 512). Sem camera valida nao corta nada.
static const int CB_S = 9, CB_SAMP = CB_S * CB_S;
static float g_tileDir[CLOUD_NT][CB_SAMP][3]; static int g_tileN[CLOUD_NT]; static bool g_tileDirInit = false;
static void initTileDirs() {   // direcoes (mundo) de uma grade de amostras em cada ladrilho; mesma projecao estereografica do kCloudFS
    for (int ty = 0; ty < CLOUD_TS; ty++) for (int tx = 0; tx < CLOUD_TS; tx++) {
        int k = ty * CLOUD_TS + tx, n = 0;
        for (int sy = 0; sy < CB_S; sy++) for (int sx = 0; sx < CB_S; sx++) {
            float px = -1.0f + 2.0f * ((float)tx + (float)sx / (float)(CB_S - 1)) / (float)CLOUD_TS;
            float py = -1.0f + 2.0f * ((float)ty + (float)sy / (float)(CB_S - 1)) / (float)CLOUD_TS;
            float r2 = px * px + py * py;
            if (r2 >= 0.995f) continue;
            float yy = (1.0f - r2) / (1.0f + r2);
            if (yy <= 0.02f) continue;
            float s = 2.0f / (1.0f + r2);
            g_tileDir[k][n][0] = px * s; g_tileDir[k][n][1] = yy; g_tileDir[k][n][2] = py * s; n++;
        }
        g_tileN[k] = n;
    }
    g_tileDirInit = true;
}
static bool dirInFrustum(float dx, float dy, float dz, float tx, float ty) {   // g_R: d_view = R * d_mundo (row-major); a camera olha para -Z
    float vx = g_R[0] * dx + g_R[1] * dy + g_R[2] * dz;
    float vy = g_R[3] * dx + g_R[4] * dy + g_R[5] * dz;
    float vz = g_R[6] * dx + g_R[7] * dy + g_R[8] * dz;
    if (vz >= 0.0f) return false;
    return std::fabs(vx) <= tx * (-vz) && std::fabs(vy) <= ty * (-vz);
}
struct CloudCull { bool all; float txD, tyD, txM, tyM; };
static CloudCull makeCloudCull() {
    CloudCull c{ true, 0, 0, 0, 0 };
    if (!FR_CLOUD_CULL || !g_haveView || !g_haveProj || g_P0 <= 0.01f || g_P1 <= 0.01f) return c;
    float hx = std::atan(1.0f / g_P0), hy = std::atan(1.0f / g_P1);
    const float mD = 0.35f, mM = 0.50f;      // folga angular (rad): ~20 graus no campo direto, ~29 no refletido (chao com normal inclinada)
    if (hx + mM >= 1.45f || hy + mM >= 1.45f) return c;   // FOV enorme: tudo visivel
    c.all = false; c.txD = std::tan(hx + mD); c.tyD = std::tan(hy + mD); c.txM = std::tan(hx + mM); c.tyM = std::tan(hy + mM);
    return c;
}
static bool tileNeeded(int k, const CloudCull& c) {
    if (c.all) return true;
    for (int i = 0; i < g_tileN[k]; i++) {
        const float* d = g_tileDir[k][i];
        if (dirInFrustum(d[0], d[1], d[2], c.txD, c.tyD)) return true;      // ceu visto direto
        if (dirInFrustum(d[0], -d[1], d[2], c.txM, c.tyM)) return true;     // ceu refletido em agua/chao horizontal
    }
    return false;
}
// v2.8.1: GERACOES. Antes cada ladrilho era refeito num instante proprio (ate varios segundos de diferenca entre vizinhos) e o vento/evolucao das oitavas
// dependem do tempo: na emenda entre ladrilhos as nuvens nao batiam e apareciam QUADRADOS de bordas retas no reflexo (pior olhando pra agua/chao, onde
// muitos ladrilhos sao necessarios ao mesmo tempo). Agora: (1) uma geracao tem UM tempo (g_genT); (2) os ladrilhos visiveis (campo de visao + espelho)
// sao desenhados no buffer de TRAS, FR_CLOUD_PER_FRAME por quadro; (3) so quando todos terminam (e passou FR_CLOUD_GEN_MIN) os buffers trocam e uma nova
// geracao comeca. O que o jogador ve (buffer da FRENTE) sempre e' coerente. Ladrilhos fora da vista ficam como estao (ate 4 s; depois entram na geracao).
static const int   FR_CLOUD_PER_FRAME = 2;      // ladrilhos 128x128 desenhados por quadro (mesmo custo por quadro da v2.8.0). Suba p/ 3~4 se as nuvens parecerem lentas
static const float FR_CLOUD_GEN_MIN   = 0.35f;  // periodo minimo (s) entre trocas de geracao; o real e' max(isto, tempo p/ desenhar os ladrilhos visiveis)
static void updateCloudCache() {
    if (!g_cloudOK || !g_cloudProg || !g_noiseTex || FR_CLOUD_LAYERS <= 0 || !g_cloudFbo2 || !g_cloudFboO) return;
    if (!g_tileDirInit) initTileDirs();
    const float now = cloudTimeSec();
    int todo[CLOUD_NT]; int nTodo = 0; bool full = false;
    if (g_cloudDirty) {                       // inicio / menu mudou: tudo de uma vez nos DOIS buffers, com o mesmo tempo
        g_cloudDirty = false; full = true;
        g_genT = now; g_genStart = now; g_swapT = now; g_swapPeriod = 0.6f;
        for (int k = 0; k < CLOUD_NT; k++) { g_genDone[k] = true; g_tileT[k] = now; g_tileOK[k] = true; }
    } else {
        CloudCull cc = makeCloudCull();
        int pending = 0;
        for (int k = 0; k < CLOUD_NT; k++) {
            if (g_tileN[k] == 0 || g_genDone[k]) continue;     // fora do disco do ceu / ja desenhado nesta geracao
            bool stale = g_tileOK[k] ? (g_genT - g_tileT[k] >= 4.0f) : true;
            if (!stale && !tileNeeded(k, cc)) continue;        // fora da vista e recente: deixa como esta
            pending++;
            if (nTodo < FR_CLOUD_PER_FRAME) todo[nTodo++] = k;
        }
        if (pending == 0) {
            if (now - g_genStart < FR_CLOUD_GEN_MIN) return;   // geracao pronta, mas ainda e' cedo pra trocar
            // v2.8.2: rotacao de 3 buffers: anterior <- frente, frente <- geracao pronta, tras <- o mais velho (sera sobrescrito)
            std::swap(g_cloudTex, g_cloudTex2); std::swap(g_cloudFbo, g_cloudFbo2);
            std::swap(g_cloudTex2, g_cloudTexO); std::swap(g_cloudFbo2, g_cloudFboO);
            g_swapPeriod = std::clamp(now - g_swapT, 0.25f, 3.0f); g_swapT = now;
            g_genT = now; g_genStart = now;
            for (int k = 0; k < CLOUD_NT; k++) g_genDone[k] = false;
            return;                                            // a geracao nova comeca a ser desenhada no proximo quadro
        }
    }
    glUseProgram(g_cloudProg); glBindVertexArray(g_vao);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, g_skyTex);   glBindSampler(2, g_sampLin);
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, g_noiseTex); glBindSampler(6, g_sampRep);
    if (LC.sky >= 0)        glUniform1i(LC.sky, 2);
    if (LC.noise >= 0)      glUniform1i(LC.noise, 6);
    if (LC.cloudA >= 0)     glUniform4f(LC.cloudA, (float)FR_CLOUD_LAYERS, FR_CLOUD_DENS, FR_CLOUD_SCALE, FR_CLOUD_SPEED);
    if (LC.cloudB >= 0)     glUniform4f(LC.cloudB, FR_CLOUD_BRIGHT, g_genT, FR_CLOUD_SKY, (float)FR_CLOUD_OCT);   // v2.8.1: tempo da GERACAO, igual p/ todos os ladrilhos
    if (LC.cloudSz >= 0)    glUniform2f(LC.cloudSz, (float)CLOUD_TEX, (float)CLOUD_TEX);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const GLint ts = CLOUD_TEX / CLOUD_TS;
    if (full) {
        glViewport(0, 0, CLOUD_TEX, CLOUD_TEX);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFbo2); glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFbo);  glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFboO); glDrawArrays(GL_TRIANGLES, 0, 3);
    } else {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_cloudFbo2);   // TRAS
        for (int i = 0; i < nTodo; i++) {     // o viewport recorta o triangulo grande no ladrilho; gl_FragCoord continua em coordenadas da textura inteira
            int k = todo[i];
            glViewport((k % CLOUD_TS) * ts, (k / CLOUD_TS) * ts, ts, ts);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            g_tileT[k] = g_genT; g_tileOK[k] = true; g_genDone[k] = true;
        }
    }
}

// roda o passe fullscreen no framebuffer de desenho atual, lendo g_copyTex (cor) e depthTex
// ---------- v2.10.0: estrelas cadentes do End (estado na CPU; o shader so desenha) ----------
#define FR_STAR_MAX 10
struct StarSlot { bool on = false; float t = 0.0f, dur = 1.5f, wait = 0.0f, sweep = 0.9f; float S[3] = {0, 1, 0}, T[3] = {1, 0, 0}; };
static StarSlot g_star[FR_STAR_MAX];
static float g_starA[FR_STAR_MAX * 4], g_starB[FR_STAR_MAX * 4], g_starC[FR_STAR_MAX * 4], g_starD[FR_STAR_MAX * 4];
static bool g_starInit = false;
static unsigned int g_starRng = 0x9e3779b9u;
static float starRand() { g_starRng = g_starRng * 1664525u + 1013904223u; return (float)(g_starRng >> 8) * (1.0f / 16777216.0f); }
static void starsEnsureInit() {
    if (g_starInit) return;
    g_starInit = true;
    for (int i = 0; i < FR_STAR_MAX; i++) {
        for (int k = 0; k < 3; k++) { g_starA[i*4+k] = g_starB[i*4+k] = g_starC[i*4+k] = g_starD[i*4+k] = 0.0f; }
        g_starA[i*4+3] = 2.0f; g_starB[i*4+3] = 0.0f; g_starC[i*4+3] = 0.1f; g_starD[i*4+3] = 0.0f;   // cos minimo 2 = nunca desenha
        g_star[i].on = false; g_star[i].wait = starRand() * 3.0f;
    }
}
// nasce uma estrela: ponto de partida preferencialmente na frente da camera (75%), arco em circulo maximo descendo na diagonal
static void starSpawn(StarSlot& s) {
    bool haveF = g_probeOK && g_haveView;
    float fx = 0.0f, fy = 0.0f, fz = 1.0f;
    if (haveF) { fx = -g_R[6]; fy = -g_R[7]; fz = -g_R[8]; }   // frente da camera no mundo = -(linha 2 de R)
    float azf = std::atan2(fx, fz), elf = std::asin(std::clamp(fy, -1.0f, 1.0f));
    float az, el;
    if (haveF && starRand() < 0.75f) { az = azf + (starRand() - 0.5f) * 2.4f; el = elf * 0.6f + 0.35f + (starRand() - 0.5f) * 0.8f; }
    else { az = starRand() * 6.2831853f; el = 0.15f + starRand() * 1.0f; }
    el = std::clamp(el, 0.12f, 1.25f);
    float ce = std::cos(el);
    float S0 = std::sin(az) * ce, S1 = std::sin(el), S2 = std::cos(az) * ce;
    float ex = S2, ez = -S0, el2 = std::sqrt(ex * ex + ez * ez); if (el2 < 1e-4f) { ex = 1.0f; ez = 0.0f; el2 = 1.0f; }
    ex /= el2; ez /= el2;                                      // E = normalize(cross(Y, S)) (horizontal)
    float nx = S1 * ez, ny = S2 * ex - S0 * ez, nz = -S1 * ex; // N = cross(S, E) (aponta pra cima)
    float fl = starRand() < 0.5f ? -1.0f : 1.0f;
    float psi = -(0.30f + 0.9f * starRand());                  // sempre descendo, diagonal (como na imagem de referencia)
    float cp = std::cos(psi) * fl, sp = std::sin(psi);
    s.S[0] = S0; s.S[1] = S1; s.S[2] = S2;
    s.T[0] = ex * cp + nx * sp; s.T[1] = ny * sp; s.T[2] = ez * cp + nz * sp;
    s.sweep = 0.7f + 0.6f * starRand(); s.dur = 1.1f + 0.9f * starRand();
}
static void starsStep(float dt) {
    starsEnsureInit();
    int n = std::clamp(FR_STAR_N, 0, FR_STAR_MAX);
    auto sm = [](float a, float b, float x) { float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    for (int i = 0; i < FR_STAR_MAX; i++) {
        StarSlot& s = g_star[i]; float* A = g_starA + i * 4; float* B = g_starB + i * 4; float* C = g_starC + i * 4; float* D = g_starD + i * 4;
        if (i >= n || g_spaceVis <= 0.002f) { s.on = false; s.wait = starRand() * 3.0f; A[3] = 2.0f; continue; }
        if (!s.on) {
            s.wait -= dt;
            if (s.wait > 0.0f) { A[3] = 2.0f; continue; }
            starSpawn(s); s.on = true; s.t = 0.0f;
        } else {
            s.t += dt;
            if (s.t >= s.dur) { s.on = false; s.wait = 0.4f + starRand() * 3.5f; A[3] = 2.0f; continue; }
        }
        float p = s.t / s.dur, th = s.sweep * p;
        float L = 0.10f + 0.22f * sm(0.0f, 0.30f, p);
        float fade = sm(0.0f, 0.12f, p) * (1.0f - sm(0.65f, 1.0f, p));
        float c = std::cos(th), sn = std::sin(th);
        A[0] = s.S[0] * c + s.T[0] * sn; A[1] = s.S[1] * c + s.T[1] * sn; A[2] = s.S[2] * c + s.T[2] * sn; A[3] = std::cos(L + 0.03f);
        B[0] = s.S[0]; B[1] = s.S[1]; B[2] = s.S[2]; B[3] = th;
        C[0] = s.T[0]; C[1] = s.T[1]; C[2] = s.T[2]; C[3] = L;
        D[0] = s.S[1] * s.T[2] - s.S[2] * s.T[1]; D[1] = s.S[2] * s.T[0] - s.S[0] * s.T[2]; D[2] = s.S[0] * s.T[1] - s.S[1] * s.T[0]; D[3] = fade;
    }
}

static void runPass(GLint w, GLint h, GLuint depthTex, bool fillOK, GLint rtW = 0, GLint rtH = 0, int ovl = 0) {   // v2.10.0: ovl 4/5 = god rays (geracao/composicao), ovl 3 = respingos de chuva, 1 = passe so do buraco negro, 2 = passe do ceu espacial + estrelas cadentes (resolucao cheia, blend dst*T + R)   // v2.7.0: rtW > 0 = desenha no alvo de resolucao reduzida
    glUseProgram(g_prog); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, fillOK ? g_fillTex : 0); glBindSampler(4, g_sampLin);
    glUniform1i(L.fill, 4); glUniform2f(L.fillOn, fillOK ? 1.0f : 0.0f, 0.0f);
    setCommonUniforms(L, w, h);
    glUniform1i(L.sky, 2); glUniform1i(L.upTex, 3);
    glUniform4f(L.params, FR_STRENGTH, FR_STEP_LEN, FR_THICKNESS, FR_FLOOR_COS);
    glUniform3f(L.params2, (float)FR_STEPS, FR_DEBUG_TINT, (float)FR_DEBUG_MODE);
    glUniform3f(L.params3, FR_F0, FR_SKY_STRENGTH, (float)FR_PLANAR_PX);
    bool probeActive = g_probeOK && g_haveView && FR_PROBE_MIX > 0.0f;
    glUniform4f(L.leafT, FR_LEAF_TOL, FR_LEAF_HOLE, FR_ENV_MIX, probeActive ? 0.0f : FR_EDGE_MIX);   // a borda estica listras; o probe a substitui
    if (L.fresPow >= 0) glUniform1f(L.fresPow, FR_FRES_POW);
    if (L.rtMode >= 0) glUniform3f(L.rtMode, rtW > 0 ? 1.0f : 0.0f, (float)rtW, (float)rtH);
    if (L.maxDist >= 0) glUniform1f(L.maxDist, FR_MAX_DIST);
    if (L.dim >= 0) glUniform4f(L.dim, g_dimVis, std::fmod(cloudTimeSec(), 3600.0f), g_endVis, (float)ovl);   // v2.8.0: sol/nuvens por dimensao
    if (L.water >= 0) glUniform4f(L.water, FR_WATER, FR_WATER_CLEAR, FR_WATER_TINT, FR_WATER_FRES);
    if (L.sun >= 0)  glUniform4f(L.sun, FR_SUN_BRIGHT, FR_SUN_SIZE, FR_SUN_AZ, FR_SUN_EL);
    if (L.sun2 >= 0) glUniform4f(L.sun2, FR_SUN_WATER, FR_SUN_GROUND, (float)FR_SUN_NIGHT, (g_sunTrkOK && FR_SUN_FOLLOW) ? 1.0f : 0.0f);
    if (L.sunAxis >= 0) glUniform1f(L.sunAxis, FR_SUN_AXIS);
    if (L.bh >= 0) glUniform4f(L.bh, FR_BH_BRIGHT, FR_BH_SIZE, FR_BH_AZ, FR_BH_EL);   // v2.9.0
    if (L.endU >= 0) glUniform4f(L.endU, FR_BH_REFL, (g_spBaked ? FR_SPACE_STR : 0.0f) * g_spaceVis, (float)std::clamp(FR_STAR_N, 0, 10), FR_STAR_BRIGHT * g_spaceVis);   // v2.10.0
    if (L.godU >= 0) glUniform4f(L.godU, FR_GOD_STR, (float)std::clamp(FR_GOD_TAPS, 4, 48), 0.92f, 0.95f);   // v2.12.0 (alcance 92% do caminho ate o sol, decaimento 0,95 por passo)
    if (ovl == 5 && g_grTex && L.godTex >= 0) {   // v2.12.0: alvo dos god rays (unidade 12, amostrador bilinear)
        glActiveTexture(GL_TEXTURE12); glBindTexture(GL_TEXTURE_2D, g_grTex); glBindSampler(12, g_sampLin);
        glUniform1i(L.godTex, 12);
    }
    if (L.rainU >= 0) glUniform4f(L.rainU, FR_RAIN_MODE > 0 ? FR_RAIN_STR : 0.0f, (float)FR_RAIN_MODE, g_rainVis, 0.0f);   // v2.11.0
    if (ovl == 2 && g_spBaked && L.spaceTex >= 0) {   // v2.11.2: nebulosa assada (unidade 11, sem sampler de objeto: usa os parametros da propria textura)
        glActiveTexture(GL_TEXTURE11); glBindTexture(GL_TEXTURE_2D, g_spTex); glBindSampler(11, 0);
        glUniform1i(L.spaceTex, 11);
    }
    if (ovl == 2) {   // v2.10.0: arcos das estrelas cadentes (a CPU os atualiza em dimStep)
        starsEnsureInit();
        if (L.starA >= 0) glUniform4fv(L.starA, FR_STAR_MAX, g_starA);
        if (L.starB >= 0) glUniform4fv(L.starB, FR_STAR_MAX, g_starB);
        if (L.starC >= 0) glUniform4fv(L.starC, FR_STAR_MAX, g_starC);
        if (L.starD >= 0) glUniform4fv(L.starD, FR_STAR_MAX, g_starD);
    }
    glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, g_skyFillOK ? g_skyFillTex : g_skyTex); glBindSampler(8, g_sampNear);   // v2.6.1
    if (L.skyFill >= 0) glUniform1i(L.skyFill, 8);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, g_sunTrkOK ? g_sunTex[g_sunIdx] : 0); glBindSampler(7, g_sampNear);
    if (L.sunTex >= 0) glUniform1i(L.sunTex, 7);
    if (g_probeOK) {
        glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, g_probeTex); glBindSampler(5, g_sampWrap);
        if (L.probe >= 0) glUniform1i(L.probe, 5);
        if (L.rot >= 0) glUniformMatrix3fv(L.rot, 1, GL_TRUE, g_R);
        if (L.probeOn >= 0) glUniform2f(L.probeOn, (g_haveView && FR_PROBE_MIX > 0.0f) ? 1.0f : 0.0f, FR_PROBE_MIX);
    }
    if (L.cloudA >= 0) {                                    // nuvens (v2.5.0: o passe principal so le o cache da cupula; as contas estao no kCloudFS)
        bool cl = g_cloudOK && g_noiseTex && FR_CLOUD_LAYERS > 0;
        static bool logged = false;
        if (!logged) { logged = true; LOGI("nuvens (cache %dx%d): passos=%d ruido=%u cache_ok=%d probe_ativo=%d", CLOUD_TEX, CLOUD_TEX, FR_CLOUD_LAYERS, g_noiseTex, (int)g_cloudOK, (int)probeActive); }
        glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, cl ? g_cloudTex : 0); glBindSampler(6, g_sampLin);
        if (L.cloudTex >= 0) glUniform1i(L.cloudTex, 6);
        glActiveTexture(GL_TEXTURE9); glBindTexture(GL_TEXTURE_2D, cl ? g_cloudTexO : 0); glBindSampler(9, g_sampLin);   // v2.8.2: geracao anterior
        if (L.cloudTexO >= 0) glUniform1i(L.cloudTexO, 9);
        if (L.cloudMix >= 0) glUniform1f(L.cloudMix, std::clamp((cloudTimeSec() - g_swapT) / g_swapPeriod, 0.0f, 1.0f));   // rampa 0->1 ate a proxima troca
        glUniform4f(L.cloudA, cl ? (float)FR_CLOUD_LAYERS : 0.0f, FR_CLOUD_DENS, FR_CLOUD_SCALE, FR_CLOUD_SPEED);
        if (L.cloudB >= 0) glUniform4f(L.cloudB, FR_CLOUD_BRIGHT, 0.0f, FR_CLOUD_SKY, (float)FR_CLOUD_OCT);
    }
    if (rtW > 0) glViewport(0, 0, rtW, rtH); else glViewport(0, 0, w, h);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (ovl) { glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE); }   // v2.9.1: dst*T + R
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (ovl) glDisable(GL_BLEND);
}

// ---------- v2.7.0: reflexo em resolucao reduzida ----------
// alvo (RGBA8, ou RGBA16F se a cena for HDR): rgb = cor do reflexo pre-multiplicada, a = opacidade. Se nao der pra criar, volta pro caminho de resolucao cheia.
static bool ensureRT(GLint rw, GLint rh, GLint fmt) {
    if (g_rtState < 0) return false;
    if (g_rtTex && g_rtW == rw && g_rtH == rh && g_rtFmt == fmt) return true;
    if (g_rtTex) { glDeleteTextures(1, &g_rtTex); g_rtTex = 0; }
    if (!g_rtFbo) glGenFramebuffers(1, &g_rtFbo);
    glGenTextures(1, &g_rtTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_rtTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, fmt, rw, rh);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_rtFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_rtTex, 0);
    GLenum st = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) { LOGI("reflexo em resolucao reduzida desligado: FBO %dx%d fmt=0x%x incompleto (0x%x)", rw, rh, fmt, st); g_rtState = -1; return false; }
    g_rtW = rw; g_rtH = rh; g_rtFmt = fmt; g_rtState = 1;
    LOGI("reflexo em resolucao reduzida: alvo %dx%d (escala %.2f) fmt=0x%x", rw, rh, FR_RES_SCALE, fmt);
    return true;
}
// composicao em resolucao cheia: lê a copia da cena, a profundidade e o alvo do reflexo; escreve so onde ha reflexo (o resto fica como esta)
static void runComposite(GLint w, GLint h, GLuint depthTex, GLint rw, GLint rh) {
    glUseProgram(g_compProg); glBindVertexArray(g_vao);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_copyTex); glBindSampler(0, g_sampNear);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, depthTex);  glBindSampler(1, g_sampNear);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, g_rtTex);   glBindSampler(4, g_sampNear);
    setCommonUniforms(LK, w, h);
    if (LK.rtex >= 0)   glUniform1i(LK.rtex, 4);
    if (LK.rtSize >= 0) glUniform2f(LK.rtSize, (float)rw, (float)rh);
    if (LK.water >= 0)  glUniform4f(LK.water, FR_WATER, FR_WATER_CLEAR, FR_WATER_TINT, FR_WATER_FRES);
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// ---------- v2.8.0: sol e nuvens por dimensao (Overworld x Nether/End) ----------
static double nowSec() { timespec tn; clock_gettime(CLOCK_MONOTONIC, &tn); return tn.tv_sec + tn.tv_nsec * 1e-9; }
static const char* dimStateName(int st) { return st == DS_OVERWORLD ? "Overworld(confirmado)" : (st == DS_OTHER ? "Nether/End" : "Overworld(assumido)"); }
static void dimSetState(int ns, const char* why, bool end = false) {
    if (ns != DS_OTHER) g_dimEnd = false; else if (end) g_dimEnd = true;   // v2.9.0: lembra se o estado Nether/End veio de evidencia de End
    if (ns == g_dimState) return;
    LOGI("dim: %s -> %s  motivo: %s", dimStateName(g_dimState), dimStateName(ns), why);
    g_dimState = ns;
}
// volta a LUT do ceu (azul padrao, confianca 0) e a LUT preenchida: o que foi aprendido na dimensao anterior nao vale na nova
static void resetSkyLut() {
    if (!g_skyTex) return;
    unsigned char lut[SKY_BINS * 8];
    for (int i = 0; i < SKY_BINS; i++) {
        float t = (float)i / (SKY_BINS - 1);
        lut[i*4+0] = (unsigned char)((0.62f + (0.42f - 0.62f) * t) * 255.f);
        lut[i*4+1] = (unsigned char)((0.78f + (0.60f - 0.78f) * t) * 255.f);
        lut[i*4+2] = 255; lut[i*4+3] = 0;
    }
    memcpy(lut + SKY_BINS * 4, lut, SKY_BINS * 4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_skyTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SKY_BINS, 2, GL_RGBA, GL_UNSIGNED_BYTE, lut);
    if (g_skyFillTex) {
        unsigned char z[SKY_BINS * 4] = {};
        glBindTexture(GL_TEXTURE_2D, g_skyFillTex);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SKY_BINS, 1, GL_RGBA, GL_UNSIGNED_BYTE, z);
    }
}
static void resetProbe() {
    if (!g_probeOK || !g_probeTex) return;
    static unsigned char pr[PROBE_W * PROBE_H * 4];
    for (int i = 0; i < PROBE_W * PROBE_H; i++) { pr[i*4+0] = 150; pr[i*4+1] = 190; pr[i*4+2] = 255; pr[i*4+3] = 0; }
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_probeTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PROBE_W, PROBE_H, GL_RGBA, GL_UNSIGNED_BYTE, pr);
}
static void resetSunTracker() {
    if (!g_sunTrkOK) return;
    float z4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (int k = 0; k < 2; k++) {
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_sunTex[k]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, z4);
    }
    g_sunLast = -1.0;
}
// a cena 3D voltou depois de uma tela de carregamento (gap = segundos sem cena; 1e9 = primeira da sessao)
static void onWorldLoad(double gap) {
    bool known = g_lastSceneT >= 0.0;
    bool memOk = known && g_dimMem != 0 && gap < FR_DIM_MEM_SEC;
    const char* rule;
    if (memOk && g_dimMem == 2)      { rule = "dimensao anterior era Nether/End -> agora Overworld (fade rapido)"; g_dimFadeIn = 1.0f; }
    else if (memOk && g_dimMem == 1) { rule = "estava mostrando ha < 5 min -> retoma, com fade lento"; g_dimFadeIn = 3.5f; }
    else                             { rule = known ? "memoria expirada -> assume Overworld, fade lento" : "primeira cena da sessao -> assume Overworld, fade lento"; g_dimFadeIn = 3.5f; }
    LOGI("dim: tela de carregamento detectada (%.1f s sem cena; memoria=%d). Regra: %s. Reset do ceu aprendido/probe.", known ? gap : -1.0, g_dimMem, rule);
    g_dimState = DS_ASSUMED; g_dimVis = 0.0f; g_dimLastT = -1.0; g_dimEnd = false; g_endVis = 0.0f; g_spaceVis = 0.0f; g_rainScore = 0.0f; g_rainOn = false; g_rainVis = 0.0f;
    g_brightN = g_voidN = g_netherN = g_dayContraN = 0;
    resetSkyLut(); resetProbe(); g_cloudDirty = true;
    if (memOk) g_sunCatchUp = true; else resetSunTracker();   // relogio do mundo continua rodando durante o carregamento; sessao nova = sol precisa travar de novo
    g_evPending = false;
}
static void runEvidence(GLint w, GLint h, GLuint depthTex) {
    glUseProgram(g_evProg); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    setCommonUniforms(LE, w, h); glUniform1i(LE.upTex, 3);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, g_sunTrkOK ? g_sunTex[g_sunIdx] : 0); glBindSampler(7, g_sampNear);
    if (LE.sunTex >= 0) glUniform1i(LE.sunTex, 7);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_evFbo);
    glViewport(0, 0, 2, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
// leitura ASSINCRONA (PBO): pede agora, le alguns quadros depois (sem esperar a GPU)
static void issueEvidenceRead() {
    GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_evFbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, g_evPbo);
    glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
}
static bool readEvidence(unsigned char* out) {
    GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, g_evPbo);
    const void* mp = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 8, GL_MAP_READ_BIT);
    bool ok = (mp != nullptr);
    if (ok) { memcpy(out, mp, 8); glUnmapBuffer(GL_PIXEL_PACK_BUFFER); }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
    return ok;
}
// v2.11.2: assa a nebulosa em 4 faixas (1 faixa por chamada) - chamar de dimStep quando o skybox esta ligado
static void spaceBakeStep() {
    if (g_spBaked || g_spFail) return;
    if (!g_spProg) {
        g_spProg = linkProg(compile(GL_VERTEX_SHADER, kHdr, kUpVS, ""), compile(GL_FRAGMENT_SHADER, kHdr, kSpaceFns, kSpBakeFS));
        if (g_spProg) {
            glGenTextures(1, &g_spTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_spTex);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1024, 512);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);     glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glGenFramebuffers(1, &g_spFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_spFbo);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_spTex, 0);
            if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) g_spProg = 0;
        }
        if (!g_spProg) { g_spFail = true; LOGI("skybox: nebulosa assada indisponivel (shader/FBO); skybox desligado (estrelas e cadentes continuam)"); return; }
    }
    glUseProgram(g_spProg); glBindVertexArray(g_vao);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_spFbo);
    glViewport(0, 0, 1024, 512);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_SCISSOR_TEST); glScissor(0, g_spBand * 128, 1024, 128);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    if (++g_spBand >= 4) { g_spBaked = true; LOGI("skybox: nebulosa assada (1024x512)"); }
}
// ---------- v2.11.1: evidencia de chuva (tracos finos no ceu) ----------
static void runRainEvidence(GLint w, GLint h, GLuint depthTex) {
    glUseProgram(g_rnProg); glBindVertexArray(g_vao);
    bindInputs(depthTex);
    setCommonUniforms(LR, w, h); glUniform1i(LR.upTex, 3);
    if (g_rnSeedLoc >= 0) glUniform1f(g_rnSeedLoc, (float)(g_evTick % 997));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_rnFbo);
    glViewport(0, 0, RN_W, RN_H);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
static void issueRainRead() {
    GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_rnFbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, g_rnPbo);
    glReadPixels(0, 0, RN_W, RN_H, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
}
static void rainEvidence() {   // le o alvo e atualiza placar/estado
    GLint oldPack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, g_rnPbo);
    const unsigned char* mp = (const unsigned char*)glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, RN_W * RN_H * 4, GL_MAP_READ_BIT);
    int hits = 0, tested = 0;
    if (mp) { for (int i = 0; i < RN_W * RN_H; i++) { hits += mp[i * 4]; tested += mp[i * 4 + 1]; } glUnmapBuffer(GL_PIXEL_PACK_BUFFER); }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPack);
    if (!mp) return;
    float thrOn = 12.0f * 50.0f / (float)std::clamp(FR_RAIN_SENS, 1, 100), thrOff = 0.4f * thrOn;
    if (tested >= 800) {                                       // ceu visivel o bastante; senao mantem o estado (olhando pro chao)
        g_rainScore = g_rainScore * 0.9f + (float)hits;
        if (!g_rainOn && g_rainScore >= thrOn) g_rainOn = true;
        else if (g_rainOn && g_rainScore <= thrOff) g_rainOn = false;
    }
    if ((g_rnLogN++ % 40) == 0) LOGI("chuva: amostras de ceu=%d tracos=%d placar=%.1f (liga>=%.1f desliga<=%.1f) estado=%d fade=%.2f", tested, hits, g_rainScore, thrOn, thrOff, (int)g_rainOn, g_rainVis);
}
static void dimEvidence(const unsigned char* b) {
    g_skyFrac = b[7] / 255.0f;   // v2.11.2: pixel 1, alfa = amostras de ceu / 48
    float nBelow = b[0] * (48.0f / 255.0f), nAbove = b[1] * (48.0f / 255.0f), lumA = b[2] / 255.0f;
    bool dayPred = b[3] > 127;
    float cr = b[4] / 255.0f, cg = b[5] / 255.0f, cb = b[6] / 255.0f, nSky = b[7] * (48.0f / 255.0f);
    float lumAll = 0.2125f * cr + 0.7154f * cg + 0.0721f * cb;
    bool haveAbove = nAbove >= 2.5f;                                      // >= 3 amostras de ceu acima do horizonte
    bool bright    = haveAbove && lumA > 0.25f;                           // ceu claro: so existe no Overworld (de dia)
    bool voidSeen  = nBelow >= 2.5f;                                      // ceu/vazio bem abaixo do horizonte: End (ou borda do mundo vista de muito alto)
    bool redFog    = nSky >= 1.5f && lumAll < 0.25f && cr > 2.0f * cb && cr > 1.8f * cg && cr > 0.04f;   // fog vermelho do Nether (v2.8.7: mais exigente: o ceu avermelhado e escuro do por do sol passava como Nether)
    bool dayDark   = dayPred && haveAbove && lumA < 0.10f;                // o relogio diz que e' dia e o ceu esta escuro: nao e' Overworld
    if (bright) g_brightN = std::min(g_brightN + 1, 12); else if (haveAbove && lumA < 0.15f) g_brightN = 0;
    g_voidN   = voidSeen ? std::min(g_voidN + 1, 12)   : std::max(g_voidN - 1, 0);
    g_netherN = redFog   ? std::min(g_netherN + 1, 12) : std::max(g_netherN - 1, 0);
    if (dayDark) g_dayContraN = std::min(g_dayContraN + 1, 12); else if (bright) g_dayContraN = 0;
    if ((g_evLogN++ % 40) == 0)
        LOGI("dim: estado=%s vis=%.2f  abaixo=%.0f acima=%.0f lumAcima=%.2f lumTodos=%.2f rgb=(%.2f,%.2f,%.2f) diaPrevisto=%d | claro=%d vazio=%d fogRed=%d diaEscuro=%d",
             dimStateName(g_dimState), g_dimVis, nBelow, nAbove, lumA, lumAll, cr, cg, cb, (int)dayPred, g_brightN, g_voidN, g_netherN, g_dayContraN);
    if (g_brightN >= 3) {                                                 // ceu claro: Overworld confirmado (valido ate o proximo carregamento)
        g_voidN = g_netherN = g_dayContraN = 0;
        dimSetState(DS_OVERWORLD, "ceu claro visto");
    } else if (g_dimState != DS_OVERWORLD) {                              // assumido (ou ja Nether/End): evidencia normal
        if (g_voidN >= 2)           dimSetState(DS_OTHER, "ceu/vazio abaixo do horizonte (End)", true);
        else if (g_netherN >= 5)    dimSetState(DS_OTHER, "fog avermelhado (Nether)");
        else if (g_dayContraN >= 3) dimSetState(DS_OTHER, "ceu escuro com sol previsto no alto");
    } else {                                                              // confirmado: so cai com evidencia forte e duradoura (travessia sem tela de carregamento detectada)
        if (g_dayContraN >= 6)                    dimSetState(DS_OTHER, "forte: ceu escuro com sol previsto no alto");
        else if (g_netherN >= 12)                 dimSetState(DS_OTHER, "forte: fog avermelhado (Nether)");
        else if (g_voidN >= 8 && g_brightN == 0)  dimSetState(DS_OTHER, "forte: vazio abaixo do horizonte sem ceu claro (End)", true);
    }
}
// roda a cada cena: evidencia (async) + fade de g_dimVis
static void dimStep(GLint w, GLint h, GLuint dtex, double now) {
    float dt = g_dimLastT < 0.0 ? 0.0f : (float)std::min(now - g_dimLastT, 0.25);
    g_dimLastT = now;
    ++g_evTick;
    if (g_evOK) {
        if (g_evPending && g_evTick - g_evIssued >= 3) {
            unsigned char b[8];
            if (readEvidence(b)) dimEvidence(b);
            g_evPending = false;
        }
        if (!g_evPending && (g_evTick % FR_EV_EVERY) == 0) {
            runEvidence(w, h, dtex); issueEvidenceRead();
            g_evPending = true; g_evIssued = g_evTick;
        }
    }
    if (g_rnOK && FR_RAIN_MODE == 1) {   // v2.11.1: evidencia de chuva (mesma cadencia, quadros diferentes da evidencia de dimensao)
        if (g_rnPending && g_evTick - g_rnIssued >= 3) { rainEvidence(); g_rnPending = false; }
        if (!g_rnPending && (g_evTick % FR_EV_EVERY) == 3) {
            runRainEvidence(w, h, dtex); issueRainRead();
            g_rnPending = true; g_rnIssued = g_evTick;
        }
    }
    g_dimMem = (g_dimState == DS_OTHER) ? 2 : 1;
    {   // v2.9.0/2.10.0: fade do buraco negro e do ceu espacial (End; 2 s entrando, 0.8 s saindo). dim_mode 1 (sol sempre ligado) os desliga, a menos que bh_mode = 2 (teste)
        bool endCond = (FR_BH_MODE == 2) || (FR_DIM_MODE != 1 && g_dimState == DS_OTHER && (FR_BH_MODE == 1 || g_dimEnd));
        float tgtE = (endCond && FR_BH_BRIGHT > 0.0f) ? 1.0f : 0.0f;
        float tgtF = (endCond && (FR_SPACE_STR > 0.0f || FR_STAR_N > 0)) ? 1.0f : 0.0f;
        float sUp = 0.5f * dt, sDn = dt / 0.8f;
        float dE = tgtE - g_endVis, sE = dE > 0.0f ? sUp : sDn;
        g_endVis = std::fabs(dE) <= sE ? tgtE : g_endVis + (dE > 0.0f ? sE : -sE);
        float dF = tgtF - g_spaceVis, sF = dF > 0.0f ? sUp : sDn;
        g_spaceVis = std::fabs(dF) <= sF ? tgtF : g_spaceVis + (dF > 0.0f ? sF : -sF);
        if (FR_SPACE_STR > 0.0f && g_spaceVis > 0.002f) spaceBakeStep();   // v2.11.2
        starsStep(dt);   // v2.10.0
        {   // v2.11.1: fade da chuva detectada (1 s subindo, 3 s descendo); fora do Overworld zera
            float tgtR = (g_rainOn && FR_RAIN_MODE == 1 && g_dimState != DS_OTHER) ? 1.0f : 0.0f;
            float dR = tgtR - g_rainVis, sR = dR > 0.0f ? dt : dt / 3.0f;
            g_rainVis = std::fabs(dR) <= sR ? tgtR : g_rainVis + (dR > 0.0f ? sR : -sR);
        }
    }
    if (FR_DIM_MODE == 1) { g_dimVis = 1.0f; return; }
    if (FR_DIM_MODE == 2) { g_dimVis = 0.0f; return; }
    float target = (g_dimState == DS_OTHER) ? 0.0f : 1.0f;
    float rate = target > g_dimVis ? 1.0f / std::max(g_dimFadeIn, 0.1f) : 1.0f / 0.8f;
    float d = target - g_dimVis, stp = rate * dt;
    g_dimVis = std::fabs(d) <= stp ? target : g_dimVis + (d > 0.0f ? stp : -stp);
}

// ---------- reflexo genérico em qualquer framebuffer (0, textura ou renderbuffer) ----------
struct Att { GLint type = 0, name = 0, w = 0, h = 0, fmt = 0; };

// lê um anexo do GL_READ_FRAMEBUFFER atual (fb != 0)
static bool queryAtt(GLenum att, Att& a) {
    GLint type = 0, name = 0;
    glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (type == GL_NONE) return false;
    glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    a.type = type; a.name = name;
    if (type == GL_TEXTURE) {
        GLint level = 0;
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL, &level);
        if (level != 0) return false;
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, name);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &a.w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &a.h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &a.fmt);
    } else if (type == GL_RENDERBUFFER) {
        GLint old = 0; glGetIntegerv(GL_RENDERBUFFER_BINDING, &old);
        glBindRenderbuffer(GL_RENDERBUFFER, name);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &a.w);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &a.h);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &a.fmt);
        glBindRenderbuffer(GL_RENDERBUFFER, old);
    } else return false;
    return a.w > 0 && a.h > 0;
}

static GLenum normDepthFmt(GLint f, bool& combined) {
    combined = false;
    switch (f) {
        case GL_DEPTH24_STENCIL8: case GL_DEPTH32F_STENCIL8: combined = true; return (GLenum)f;
        case GL_DEPTH_STENCIL: combined = true; return GL_DEPTH24_STENCIL8;
        case GL_DEPTH_COMPONENT16: case GL_DEPTH_COMPONENT24: case GL_DEPTH_COMPONENT32F: return (GLenum)f;
        case GL_DEPTH_COMPONENT: return GL_DEPTH_COMPONENT24;
    }
    return 0;
}

static GLuint g_depthTex; static GLint g_dW, g_dH; static GLenum g_dFmt;
static int g_rfLogs = 0;


// v2.12.0: god rays = geracao (alvo pequeno, limpo) + composicao aditiva no FBO de saida que ja esta ligado
static bool ensureGodRT(int gw, int gh) {
    if (g_grTex && g_grW == gw && g_grH == gh) return true;
    if (!g_grFbo) glGenFramebuffers(1, &g_grFbo);
    if (g_grTex) { glDeleteTextures(1, &g_grTex); g_grTex = 0; }
    glGenTextures(1, &g_grTex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_grTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, gw, gh);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_grFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_grTex, 0);
    bool ok = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    g_grW = gw; g_grH = gh;
    if (!ok) { g_grFail = true; LOGI("god rays: FBO %dx%d incompleto; desligado", gw, gh); }
    else LOGI("god rays: alvo %dx%d", gw, gh);
    return ok;
}
static void runGodRays(GLint w, GLint h, GLuint depthTex, bool fillOK) {
    const float sc = std::clamp(FR_GOD_RES, 0.10f, 0.50f);
    const int gw = std::max(32, (int)std::ceil((float)w * sc)), gh = std::max(18, (int)std::ceil((float)h * sc));
    GLint prevFb = 0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFb);
    if (!ensureGodRT(gw, gh)) { glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prevFb); return; }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_grFbo);
    glDisable(GL_SCISSOR_TEST); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    static const GLfloat kZ[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glClearBufferfv(GL_COLOR, 0, kZ);
    runPass(w, h, depthTex, fillOK, gw, gh, 4);                 // geracao
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prevFb);
    runPass(w, h, depthTex, fillOK, 0, 0, 5);                   // composicao (resolucao cheia, aditiva)
}
static bool reflectInner(GLuint fb, GLint sw, GLint sh, const char* why) {
    {   // v2.8.0: a cena 3D voltou depois de uma pausa longa (tela de carregamento = troca de mundo/dimensao)?
        const double tnow = nowSec();
        if (!g_gapHandled && (g_lastSceneT < 0.0 || tnow - g_lastSceneT > (double)FR_DIM_GAP)) {
            g_gapHandled = true;
            onWorldLoad(g_lastSceneT < 0.0 ? 1.0e9 : tnow - g_lastSceneT);
        }
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
    Att col, dep; GLint w = 0, h = 0; GLenum dfmt = 0; bool combined = false; GLuint depthSrc = 0;
    if (fb == 0) {
        GLint ds = 0, ss = 0;
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_DEPTH, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &ds);
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_STENCIL, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &ss);
        if (ds <= 0) { if (g_rfLogs++ < 12) LOGI("[%s] FBO 0 sem profundidade (ds=%d ss=%d)", why, ds, ss); return false; }
        w = sw; h = sh; col.fmt = GL_RGBA8;
        if (ds >= 24 && ss > 0) { dfmt = GL_DEPTH24_STENCIL8; combined = true; }
        else if (ds >= 32) dfmt = GL_DEPTH_COMPONENT32F;
        else if (ds >= 24) dfmt = GL_DEPTH_COMPONENT24;
        else dfmt = GL_DEPTH_COMPONENT16;
    } else {
        bool hc = queryAtt(GL_COLOR_ATTACHMENT0, col);
        bool hd = queryAtt(GL_DEPTH_ATTACHMENT, dep) || queryAtt(GL_DEPTH_STENCIL_ATTACHMENT, dep);
        if (!hc || !hd) { if (g_rfLogs++ < 12) LOGI("[%s] fbo %u ignorado: cor=%d prof=%d", why, fb, (int)hc, (int)hd); return false; }
        w = col.w; h = col.h;
        if (dep.w != w || dep.h != h) { if (g_rfLogs++ < 12) LOGI("[%s] fbo %u tamanhos diferentes cor=%dx%d prof=%dx%d", why, fb, w, h, dep.w, dep.h); return false; }
        if (w * 2 < sw) return false;   // passe pequeno demais (sombra, minimapa...), não é a cena principal
        dfmt = normDepthFmt(dep.fmt, combined);
        if (!dfmt) { if (g_rfLogs++ < 12) LOGI("[%s] formato de profundidade 0x%x nao suportado", why, dep.fmt); return false; }
        if (dep.type == GL_TEXTURE) depthSrc = (GLuint)dep.name;
    }
    GLint cf = GL_RGBA8;
    if (col.fmt == GL_RGBA16F || col.fmt == GL_R11F_G11F_B10F || col.fmt == GL_RGB16F || col.fmt == GL_RGBA32F || col.fmt == GL_RGB32F) cf = GL_RGBA16F;
    ensureColorCopy(w, h, cf);

    if (!depthSrc && (!g_depthTex || g_dW != w || g_dH != h || g_dFmt != dfmt)) {
        if (g_depthTex) glDeleteTextures(1, &g_depthTex);
        glGenTextures(1, &g_depthTex); glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, g_depthTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, dfmt, w, h);
        g_dW = w; g_dH = h; g_dFmt = dfmt;
    }
    // copia cor (+ profundidade, quando ela não é uma textura que já dá pra amostrar direto)
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_copyFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_copyTex, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    GLbitfield mask = GL_COLOR_BUFFER_BIT;
    if (!depthSrc) {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, combined ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g_depthTex, 0);
        mask |= GL_DEPTH_BUFFER_BIT;
    }
    glDisable(GL_SCISSOR_TEST);
    while (glGetError() != GL_NO_ERROR) {}
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, mask, GL_NEAREST);
    GLenum err = glGetError();
    GLenum st = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    bool good = (err == GL_NO_ERROR && st == GL_FRAMEBUFFER_COMPLETE);
    if (g_rfLogs++ < 12)
        LOGI("[%s] fb=%u %dx%d (tela %dx%d) corFmt=0x%x profFmt=0x%x profTex=%u blitErr=0x%x fboSt=0x%x draws=%d",
             why, fb, w, h, sw, sh, col.fmt, dfmt, depthSrc, err, st, g_cur->draws);
    if (!good) return false;

    updateUp(w, h, depthSrc ? depthSrc : g_depthTex);
    dimStep(w, h, depthSrc ? depthSrc : g_depthTex, nowSec());   // v2.8.0
    {   // v2.7.0: aprendizado ALTERNADO (cada passe roda na mesma taxa de antes, mas em quadros diferentes: sem pico de frame time)
        const GLuint dtex = depthSrc ? depthSrc : g_depthTex;
        const int lt = g_learnTick++;
        if ((lt & 1) == 0) { updateSky(w, h, dtex, (float)FR_LEARN_EVERY); updateSkyFill(); }   // quadros pares: ceu (LUT) + LUT preenchida
        else               { updateProbe(w, h, dtex, (float)FR_LEARN_EVERY); }                    // quadros impares: probe por direcao
        if ((lt & 3) == 3) updateSunTrack(w, h, dtex);                                            // 1 a cada 4 quadros, no quadro do probe
    }
    bool fillOK = updateFill(w, h, depthSrc ? depthSrc : g_depthTex);
    updateCloudCache();

    // v2.7.0: reflexo em resolucao reduzida. 1o o passe principal no alvo (limpo em vez de carregado), depois a composicao em resolucao cheia (mais abaixo).
    bool half = false; GLint rw = 0, rh = 0;
    if (FR_DEBUG_MODE == 0 && FR_RES_SCALE < 0.97f && g_compProg && g_rtState >= 0) {
        rw = std::max(1, (int)std::ceil((float)w * FR_RES_SCALE)); rh = std::max(1, (int)std::ceil((float)h * FR_RES_SCALE));
        half = ensureRT(rw, rh, cf);
        if (half) {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_rtFbo);
            glDisable(GL_SCISSOR_TEST); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            static const GLfloat kZero4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            glClearBufferfv(GL_COLOR, 0, kZero4);
            runPass(w, h, depthSrc ? depthSrc : g_depthTex, fillOK, rw, rh);
        }
    }

    // saída
    if (fb == 0) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    } else {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_outFbo);
        if (col.type == GL_TEXTURE) glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)col.name, 0);
        else glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, (GLuint)col.name);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            if (g_rfLogs++ < 12) LOGI("[%s] FBO de saída incompleto", why);
            return false;
        }
    }
    if (half) runComposite(w, h, depthSrc ? depthSrc : g_depthTex, rw, rh);
    else runPass(w, h, depthSrc ? depthSrc : g_depthTex, fillOK);
    if (FR_GOD_STR > 0.0f && !g_grFail && FR_SUN_BRIGHT > 0.0f && g_dimVis > 0.01f && g_skyFrac > 0.0f && g_probeOK && g_haveView)   // v2.12.0: god rays
        runGodRays(w, h, depthSrc ? depthSrc : g_depthTex, fillOK);
    if ((FR_SPACE_STR > 0.0f || FR_STAR_N > 0) && g_spaceVis > 0.002f && g_skyFrac > 0.0f && g_probeOK && g_haveView)   // v2.10.0: skybox de espaco + estrelas cadentes do End (resolucao cheia)
        runPass(w, h, depthSrc ? depthSrc : g_depthTex, fillOK, 0, 0, 2);
    if (FR_RAIN_MODE > 0 && FR_RAIN_STR > 0.0f && (FR_RAIN_MODE == 2 || g_rainVis > 0.01f) && g_dimVis > 0.01f && g_skyFrac < 0.98f && g_probeOK && g_haveView)   // v2.11.0: respingos de chuva no chao (Overworld)
        runPass(w, h, depthSrc ? depthSrc : g_depthTex, fillOK, 0, 0, 3);
    if (FR_BH_BRIGHT > 0.0f && g_endVis > 0.002f && g_probeOK && g_haveView)   // buraco negro SEMPRE no passe proprio (resolucao cheia; fica por cima da neblina)
        runPass(w, h, depthSrc ? depthSrc : g_depthTex, fillOK, 0, 0, 1);
    if (fb != 0) {
        if (col.type == GL_TEXTURE) glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        else glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, 0);
    }
    return true;
}

// chamar sempre com g_inside = true
static bool reflectFb(GLuint fb, const char* why) {
    if (!g_enabled) return false;
    EGLDisplay dpy = eglGetCurrentDisplay(); EGLSurface sf = eglGetCurrentSurface(EGL_DRAW);
    EGLint sw = 0, sh = 0;
    if (!dpy || !sf || !eglQuerySurface(dpy, sf, EGL_WIDTH, &sw) || !eglQuerySurface(dpy, sf, EGL_HEIGHT, &sh) || sw <= 0 || sh <= 0) return false;
    pickProj(); pickView();
    Saved sv; saveState(sv);
    ensureGL();
    bool ok = (g_prog != 0 && g_prog != 0xFFFFFFFF) && reflectInner(fb, sw, sh, why);
    if (ok) { g_lastSceneFbo = fb; g_lastSceneT = nowSec(); g_gapHandled = false; }   // v2.8.0: marca a ultima cena desenhada
    if (ok && (++g_diagN % 300) == 0) {      // v2.0.2: diagnostico (1 leitura 1x1 a cada 300 frames)
        unsigned char px[4] = {0,0,0,0};
        glBindFramebuffer(GL_READ_FRAMEBUFFER, g_upFbo[g_upIdx]);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        LOGI("estado up: y=%.2f z=%.2f confianca_matriz=%.2f view=%d submerso=%.2f", px[0]/255.f*2.f-1.f, px[1]/255.f*2.f-1.f, px[2]/255.f, (int)g_haveView, px[3]/255.f);
        if (g_sunTrkOK) {
            float sv[4] = {0,0,0,0};
            glBindFramebuffer(GL_READ_FRAMEBUFFER, g_sunFbo[g_sunIdx]);
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, sv);
            LOGI("sol: angulo=%.1f graus (0=nascente, 90=zenite) confianca=%.2f%s", sv[0] * 57.29578f, sv[1], sv[1] > 0.3f ? "" : "  (nao travou: precisa ver o sol do vanilla, de dia)");
        }
    }
    restoreState(sv);
    while (glGetError() != GL_NO_ERROR) {}
    return ok;
}

// ---------------- v2.12.1: guarda anti-contagem-dupla (hooks substitutos) ----------------
// Um hook substituto (ex.: glBindFramebufferOES) pode cair, la dentro do driver, no hook normal (glBindFramebuffer).
// Cada FAMILIA tem um contador por thread: a 1a entrada faz a logica do mod, as aninhadas so repassam pra funcao original.
enum Fam { F_DRAW, F_BIND, F_FBTEX, F_FBRB, F_DEL, F_INVAL, F_CLEAR, F_ENABLE, F_DISABLE, F_UNIF, F_SWAP, F_N };
static thread_local int g_fam[F_N];
static inline bool famBusy(int f) { return g_fam[f] > 0; }
struct FamScope { int f; explicit FamScope(int f_) : f(f_) { g_fam[f]++; } ~FamScope() { g_fam[f]--; } };

// ---------------- v2.12.2: CORRECAO PARA GPUs ARM MALI / IMMORTALIS ----------------
// Fonte: Arm "GPU Errata for Application Developers" (SDEN-3735689 v5.0), erratum 4312758 (Categoria A, OpenGL ES, drivers r35p0 em diante, SEM correcao no driver):
//   "Incorrect rendering when glInvalidateFramebuffer() used in a render pass with no draw calls". Quando dois FBOs dividem a mesma textura de cor (o mod anexa a textura de cor
//   do jogo no FBO de saida) e um FBO faz glInvalidateFramebuffer num passe SEM nenhum draw, uma leitura posterior da textura pode pegar a superficie fisica errada (imagem corrompida/velha).
//   Contorno documentado pela Arm: nao usar glInvalidateFramebuffer em passes sem draws. Como invalidar e so uma dica de desempenho (nunca muda o resultado), o hook simplesmente
//   NAO repassa a chamada ao driver quando o passe atual nao tem draws. So em GPU Mali/Immortalis (em Adreno/outros a chamada segue normal).
// A Mali-G615 (Dimensity 7300 etc.) esta na serie Immortalis-G715 do documento.
static const bool FR_MALI_FIX = true;
static bool g_optMaliFix  = true;   // menu "mali_fix"  (liga/desliga em tempo real)
static bool g_optAltHooks = true;   // menu "alt_hooks" (liga/desliga em tempo real)
static int g_maliState = -1;   // -1 ainda nao consultado | 0 nao e Mali | 1 Mali/Immortalis
static int g_maliDdk = 0;      // versao do driver Arm (rNNpM -> NN); 0 = nao identificada
static bool isMali() {
    if (g_maliState >= 0) return g_maliState == 1;
    const char* ren = (const char*)glGetString(GL_RENDERER);
    if (!ren) return false;    // sem contexto GL nesta thread agora: tenta de novo na proxima chamada
    const char* ven = (const char*)glGetString(GL_VENDOR);
    const char* ver = (const char*)glGetString(GL_VERSION);
    bool m = strstr(ren, "Mali") || strstr(ren, "Immortalis") || (ven && strstr(ven, "ARM"));
    if (m && ver) { const char* q = strstr(ver, ".r"); if (q && q[2] >= '0' && q[2] <= '9') g_maliDdk = atoi(q + 2); }
    g_maliState = m ? 1 : 0;
    LOGI("gpu: renderer='%s' vendor='%s' versao='%s' mali=%d driver=r%d", ren, ven ? ven : "?", ver ? ver : "?", (int)m, g_maliDdk);
    return m;
}
// true = NAO repassar o invalidate/discard ao driver
static bool maliSkipInvalidate(const char* who, GLenum target) {
    if (!FR_MALI_FIX || !g_optMaliFix || g_inside) return false;
    if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER) return false;
    if (g_cur == &g_fbo0 || g_passDraws > 0) return false;      // FBO 0 nao tem textura compartilhada; passe com draws nao sofre do erratum
    if (!isMali() || (g_maliDdk != 0 && g_maliDdk < 35)) return false;
    static int logs = 0;
    if (logs++ < 10) LOGI("mali: %s ignorado (passe sem draws, fbo=%u) - erratum Arm 4312758", who, g_cur->fbo);
    return true;
}

// ---------------- detours ----------------
// Corpos compartilhados entre o hook normal e os substitutos (recebem a 'original' de quem chamou).
static void bindImpl(void (*orig)(GLenum, GLuint), GLenum target, GLuint fb) {
    if (g_inside) { orig(target, fb); return; }
    bool draw = (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER);
    if (draw && fb == 0 && !g_done && !clearPreferred()) {
        // a cena foi desenhada num FBO do jogo e agora vai pro framebuffer 0: tenta os FBOs com mais draws
        FboInfo* cand[16]; int n = 0;
        for (auto& kv : g_fbo) if (sceneReady(&kv.second) && n < 16) cand[n++] = &kv.second;
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (cand[j]->ddraws > cand[i]->ddraws) std::swap(cand[i], cand[j]);
        for (int i = 0; i < n && !g_done; i++) {
            g_inside = true; bool ok = reflectFb(cand[i]->fbo, "bind0"); g_inside = false;
            if (ok) { g_done = true; g_trigC++; }
        }
    }
    orig(target, fb);
    if (draw) {
        g_passDraws = 0;
        if (fb == 0) g_cur = &g_fbo0;
        else { FboInfo& f = g_fbo[fb]; f.fbo = fb; g_cur = &f; }
    }
}
static void d_bind(GLenum target, GLuint fb) {
    if (famBusy(F_BIND)) { o_bind(target, fb); return; }
    FamScope sc(F_BIND); bindImpl(o_bind, target, fb);
}
static void fbTex2DTrack(GLenum target, GLenum att, GLenum textarget, GLuint tex, GLint level) {
    if (g_inside || g_cur == &g_fbo0 || (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER)) return;
    bool t2d = (textarget == GL_TEXTURE_2D && level == 0);
    if (att == GL_COLOR_ATTACHMENT0) g_cur->color = t2d ? tex : 0;
    else if (att == GL_DEPTH_ATTACHMENT || att == GL_DEPTH_STENCIL_ATTACHMENT) g_cur->depth = t2d ? tex : 0;
}
static void d_fbTex2D(GLenum target, GLenum att, GLenum textarget, GLuint tex, GLint level) {
    if (famBusy(F_FBTEX)) { o_fbTex2D(target, att, textarget, tex, level); return; }
    FamScope sc(F_FBTEX); o_fbTex2D(target, att, textarget, tex, level); fbTex2DTrack(target, att, textarget, tex, level);
}
static void fbRbTrack(GLenum target, GLenum att, GLenum rbt, GLuint rb) {
    (void)rbt; (void)rb;
    if (g_inside || g_cur == &g_fbo0 || (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER)) return;
    if (att == GL_COLOR_ATTACHMENT0) g_cur->color = 0;
    else if (att == GL_DEPTH_ATTACHMENT || att == GL_DEPTH_STENCIL_ATTACHMENT) g_cur->depth = 0;
}
static void d_fbRb(GLenum target, GLenum att, GLenum rbt, GLuint rb) {
    if (famBusy(F_FBRB)) { o_fbRb(target, att, rbt, rb); return; }
    FamScope sc(F_FBRB); o_fbRb(target, att, rbt, rb); fbRbTrack(target, att, rbt, rb);
}
static void delFboPre(GLsizei n, const GLuint* ids) {
    if (g_inside || !ids) return;
    for (GLsizei i = 0; i < n; i++) {
        auto it = g_fbo.find(ids[i]);
        if (it != g_fbo.end()) { if (g_cur == &it->second) g_cur = &g_fbo0; g_fbo.erase(it); }
    }
}
static void d_delFbo(GLsizei n, const GLuint* ids) {
    if (famBusy(F_DEL)) { o_delFbo(n, ids); return; }
    FamScope sc(F_DEL); delFboPre(n, ids); o_delFbo(n, ids);
}
static inline void countDraw() {
    if (g_dtOn < 0) g_dtOn = glIsEnabled(GL_DEPTH_TEST) ? 1 : 0;
    g_cur->draws++; if (g_dtOn) g_cur->ddraws++;
    g_passDraws++;
}
static void enablePre(GLenum cap) { if (!g_inside && cap == GL_DEPTH_TEST) g_dtOn = 1; }
static void d_enable(GLenum cap) { if (famBusy(F_ENABLE)) { o_enable(cap); return; } FamScope sc(F_ENABLE); enablePre(cap); o_enable(cap); }
static void d_drawElems(GLenum m, GLsizei c, GLenum t, const void* i) { if (famBusy(F_DRAW)) { o_drawElems(m, c, t, i); return; } FamScope sc(F_DRAW); if (!g_inside) countDraw(); o_drawElems(m, c, t, i); }
static void d_drawArrays(GLenum m, GLint f, GLsizei c) { if (famBusy(F_DRAW)) { o_drawArrays(m, f, c); return; } FamScope sc(F_DRAW); if (!g_inside) countDraw(); o_drawArrays(m, f, c); }

static void d_drawElemsInst(GLenum m, GLsizei c, GLenum t, const void* i, GLsizei n) { if (famBusy(F_DRAW)) { o_drawElemsInst(m, c, t, i, n); return; } FamScope sc(F_DRAW); if (!g_inside) countDraw(); o_drawElemsInst(m, c, t, i, n); }
static void d_drawArraysInst(GLenum m, GLint f, GLsizei c, GLsizei n) { if (famBusy(F_DRAW)) { o_drawArraysInst(m, f, c, n); return; } FamScope sc(F_DRAW); if (!g_inside) countDraw(); o_drawArraysInst(m, f, c, n); }

// Gatilho A: o jogo descarta/invalida a profundidade do FBO 0 -> a cena 3D acabou de ser desenhada
static void onInvalidate(const char* who, GLenum target, GLsizei n, const GLenum* a) {
    if (g_inside || !a) return;
    bool depth = false;
    for (GLsizei i = 0; i < n; i++)
        if (a[i] == GL_DEPTH || a[i] == GL_DEPTH_ATTACHMENT || a[i] == GL_DEPTH_STENCIL_ATTACHMENT) depth = true;
    bool tgt = (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER);
    if (g_evtLogs++ < 40)
        LOGI("evento %s frame=%d target=0x%x n=%d a0=0x%x depth=%d fbo=%u draws=%d", who, g_frame, target, n, n ? a[0] : 0, (int)depth, g_cur == &g_fbo0 ? 0u : g_cur->fbo, g_cur->draws);
    if (depth && tgt && !g_done && !clearPreferred() && sceneReady(g_cur)) {
        g_inside = true; bool ok = reflectFb(g_cur == &g_fbo0 ? 0u : g_cur->fbo, who); g_inside = false;
        if (ok) { g_done = true; g_trigA++; }
    }
}
// Gatilho principal (v1.3): o jogo limpa a profundidade (p/ desenhar a mão) -> o mundo está completo agora
static void onDepthClear(const char* who) {
    if (g_inside) return;
    static int logs = 0;
    if (logs++ < 40) LOGI("clear de profundidade via %s frame=%d fbo=%u draws=%d feito=%d", who, g_frame, g_cur == &g_fbo0 ? 0u : g_cur->fbo, g_cur->draws, (int)g_done);
    if (sceneReady(g_cur)) g_lastClearFrame = g_frame;     // v2.2.1: lembra que o jogo faz o clear (preferido)
    if (g_done || !sceneReady(g_cur)) return;
    g_inside = true; bool ok = reflectFb(g_cur == &g_fbo0 ? 0u : g_cur->fbo, who); g_inside = false;
    if (ok) { g_done = true; g_trigD++; }
}
static void d_clear(GLbitfield m) { if (famBusy(F_CLEAR)) { o_clear(m); return; } FamScope sc(F_CLEAR); if (m & GL_DEPTH_BUFFER_BIT) onDepthClear("glClear"); o_clear(m); }
static void d_clearFi(GLenum b, GLint i, GLfloat d, GLint st) { if (famBusy(F_CLEAR)) { o_clearFi(b, i, d, st); return; } FamScope sc(F_CLEAR); if (b == GL_DEPTH_STENCIL) onDepthClear("glClearBufferfi"); o_clearFi(b, i, d, st); }
static void d_clearFv(GLenum b, GLint i, const GLfloat* v) { if (famBusy(F_CLEAR)) { o_clearFv(b, i, v); return; } FamScope sc(F_CLEAR); if (b == GL_DEPTH) onDepthClear("glClearBufferfv"); o_clearFv(b, i, v); }

static void d_invalidate(GLenum t, GLsizei n, const GLenum* a) { if (famBusy(F_INVAL)) { o_invalidate(t, n, a); return; } FamScope sc(F_INVAL); onInvalidate("glInvalidateFramebuffer", t, n, a); if (maliSkipInvalidate("glInvalidateFramebuffer", t)) return; o_invalidate(t, n, a); }

static int g_dtOffDraws = -1;   // draws no 1º glDisable(GL_DEPTH_TEST) do frame (início provável do UI)
static void disablePre(GLenum cap) {
    if (!g_inside && cap == GL_DEPTH_TEST) {
        g_dtOn = 0;
        if (g_cur == &g_fbo0 && g_dtOffDraws < 0 && g_fbo0.draws >= 10) g_dtOffDraws = g_fbo0.draws;
        // gatilho "antes da UI": o jogo desliga o teste de profundidade pra desenhar a UI -> o mundo está pronto
        if (FR_UI_TRIGGER && !g_done && !clearPreferred() && sceneReady(g_cur)) {
            g_inside = true; bool ok = reflectFb(g_cur == &g_fbo0 ? 0u : g_cur->fbo, "depthOff"); g_inside = false;
            if (ok) { g_done = true; g_trigE++; }
        }
    }
}
static void d_disable(GLenum cap) {
    if (famBusy(F_DISABLE)) { o_disable(cap); return; }
    FamScope sc(F_DISABLE); disablePre(cap); o_disable(cap);
}

static void captureProj(const GLfloat* m) {
    float p0, p1, A, B; bool rm = false;
    if (m[11] == -1.0f && m[15] == 0.0f)      { p0 = m[0]; p1 = m[5]; A = m[10]; B = m[14]; }   // coluna-major
    else if (m[14] == -1.0f && m[15] == 0.0f) { p0 = m[0]; p1 = m[5]; A = m[10]; B = m[11]; rm = true; }   // transposta
    else return;
    if (!(p0 > 0.2f && p0 < 12.0f && p1 > 0.2f && p1 < 12.0f)) return;
    g_projRowMajor = rm;
    for (int i = 0; i < g_pcN; i++)
        if (std::fabs(g_pc[i].p0 - p0) < 1e-4f && std::fabs(g_pc[i].p1 - p1) < 1e-4f) { g_pc[i].n++; return; }
    if (g_pcN < 6) g_pc[g_pcN++] = {p0, p1, A, B, 1};
}

// v1.8.0: procura, entre as matrizes 4x4 que o jogo envia, a da CAMERA. Duas hipoteses por matriz M:
//  (0) M ja e' uma view/modelview rigida;  (1) M e' viewProj => V = P^-1 * M (P conhecida da captura de projecao).
// Vale se a ultima linha for (0,0,0,1) e as colunas 3x3 forem ortonormais; descarta identidade (modelos so com translacao).
static inline float matE(const float* m, int r, int c) { return g_projRowMajor ? m[r * 4 + c] : m[c * 4 + r]; }
static void captureView(const float* m) {
    if (!g_haveProj) return;
    for (int mode = 0; mode < 2; mode++) {
        float V[4][4];
        if (mode == 0) {
            for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) V[r][c] = matE(m, r, c);
        } else {
            if (std::fabs(g_B) < 1e-6f) continue;
            for (int c = 0; c < 4; c++) {
                V[0][c] = matE(m, 0, c) / g_P0;
                V[1][c] = matE(m, 1, c) / g_P1;
                V[2][c] = -matE(m, 3, c);
                V[3][c] = (matE(m, 2, c) + g_A * matE(m, 3, c)) / g_B;
            }
        }
        if (std::fabs(V[3][0]) > 2e-3f || std::fabs(V[3][1]) > 2e-3f || std::fabs(V[3][2]) > 2e-3f || std::fabs(V[3][3] - 1.0f) > 2e-3f) continue;
        bool ok = true;
        for (int a = 0; a < 3 && ok; a++) {
            float n2 = 0; for (int r = 0; r < 3; r++) n2 += V[r][a] * V[r][a];
            if (std::fabs(n2 - 1.0f) > 0.02f) ok = false;
            for (int b = a + 1; b < 3 && ok; b++) {
                float d = 0; for (int r = 0; r < 3; r++) d += V[r][a] * V[r][b];
                if (std::fabs(d) > 0.02f) ok = false;
            }
        }
        if (!ok) continue;
        float di = 0; for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) di += std::fabs(V[r][c] - (r == c ? 1.0f : 0.0f));
        if (di < 0.05f) continue;
        g_vcSeen++;
        float rr[9]; for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) rr[r * 3 + c] = V[r][c];
        for (int i = 0; i < g_vcN; i++) {
            float md = 0; for (int k = 0; k < 9; k++) md = std::max(md, std::fabs(g_vc[i].r[k] - rr[k]));
            if (md < 2e-3f) { g_vc[i].n++; return; }
        }
        if (g_vcN < 8) { memcpy(g_vc[g_vcN].r, rr, sizeof rr); g_vc[g_vcN].n = 1; g_vcN++; }
        return;
    }
}
// v2.0.1: escolha com CONTINUIDADE (antes: voto simples por frame, que alternava entre a matriz da camera e outras matrizes rigidas
// - sombra, entidades, mao - e as nuvens/probe "pulavam" ou sumiam). Tambem roda NA HORA do reflexo (so com o mundo ja desenhado,
// antes da mao), em vez de usar a matriz do frame anterior (1 frame de atraso => desacordo com o "pra cima" ao girar a camera).
static void pickProj() {
    int ti = -1, tn = 0;
    for (int i = 0; i < g_pcN; i++) if (g_pc[i].n > tn) { tn = g_pc[i].n; ti = i; }
    if (ti < 0) return;
    int bi = ti;
    if (g_haveProj) {
        int ci = -1, cn = 0;
        for (int i = 0; i < g_pcN; i++)
            if (std::fabs(g_pc[i].p0 - g_P0) < 0.04f * g_P0 && std::fabs(g_pc[i].p1 - g_P1) < 0.04f * g_P1 && g_pc[i].n > cn) { cn = g_pc[i].n; ci = i; }
        if (ci >= 0 && cn * 5 >= tn * 2) bi = ci;      // continuidade vale se tiver >= 40% dos votos do mais votado
    }
    g_P0 = g_pc[bi].p0; g_P1 = g_pc[bi].p1; g_A = g_pc[bi].A; g_B = g_pc[bi].B; g_haveProj = true;
}
static void pickView() {
    int ti = -1, tn = 0;
    for (int i = 0; i < g_vcN; i++) if (g_vc[i].n > tn) { tn = g_vc[i].n; ti = i; }
    if (ti < 0 || tn < 2) return;                      // sem candidata confiavel: mantem a ultima
    int bi = ti;
    if (g_haveView) {
        int ci = -1; float cd = 1e9f;
        for (int i = 0; i < g_vcN; i++) {
            if (g_vc[i].n < 2 || g_vc[i].n * 5 < tn * 2) continue;
            float md = 0, sd = 0;
            for (int k = 0; k < 9; k++) { float d = std::fabs(g_vc[i].r[k] - g_R[k]); md = std::max(md, d); sd += d; }
            if (md < 0.6f && sd < cd) { cd = sd; ci = i; }   // a mais proxima da anterior (a camera gira aos poucos)
        }
        if (ci >= 0) bi = ci;
    }
    memcpy(g_R, g_vc[bi].r, sizeof g_R); g_haveView = true; g_lastVbn = g_vc[bi].n;
}
static void uniPre(GLsizei cnt, const GLfloat* v) { if (!g_inside && cnt >= 1 && v) { captureProj(v); captureView(v); } }
static void d_uniMat4(GLint loc, GLsizei cnt, GLboolean tr, const GLfloat* v) {
    if (famBusy(F_UNIF)) { o_uniMat4(loc, cnt, tr, v); return; }
    FamScope sc(F_UNIF); uniPre(cnt, v); o_uniMat4(loc, cnt, tr, v);
}

static void swapPre() {
    // Gatilho B (fallback): nenhum gatilho disparou neste frame
    if (FR_SWAP_FALLBACK && !g_done && !g_inside && sceneReady(&g_fbo0)) {
        g_inside = true; bool ok = reflectFb(0, "swap"); g_inside = false;
        if (ok) { g_done = true; g_trigB++; }
    }
    pickProj(); pickView();            // fallback p/ o proximo frame (o reflexo reescolhe com as matrizes do proprio frame)
    g_pcN = 0; g_vcN = 0;
    if (!g_done) g_missFrames++;
    if (g_frame % 300 == 299) {
        LOGI("view: ok=%d topN=%d rigidas_no_frame=%d  cima_no_view=(%.2f,%.2f,%.2f)  rowmajor=%d", (int)g_haveView, g_lastVbn, g_vcSeen, g_R[1], g_R[4], g_R[7], (int)g_projRowMajor);
    }
    g_vcSeen = 0;
    if (++g_frame % 300 == 0) {
        LOGI("sem_reflexo=%d (frames) ult_fbo=%u", g_missFrames, g_lastSceneFbo);
        LOGI("frame %d: refletiu=%d gatilhoA=%d gatilhoB=%d bind0=%d clear=%d depthOff=%d fbo0draws=%d dtOff1=%d fbos=%zu proj=%d P=(%.3f,%.3f) AB=(%.4f,%.4f)",
             g_frame, (int)g_done, g_trigA, g_trigB, g_trigC, g_trigD, g_trigE, g_fbo0.draws, g_dtOffDraws, g_fbo.size(), (int)g_haveProj, g_P0, g_P1, g_A, g_B);
    }
    for (auto& kv : g_fbo) { kv.second.draws = 0; kv.second.ddraws = 0; }
    g_fbo0.draws = 0; g_fbo0.ddraws = 0; g_done = false; g_dtOffDraws = -1; g_dtOn = -1; g_passDraws = 0;
}
static EGLBoolean d_swap(EGLDisplay d, EGLSurface s) {
    if (famBusy(F_SWAP)) return o_swap(d, s);
    FamScope sc(F_SWAP); swapPre();
    return o_swap(d, s);
}

// ---------------- instalação ----------------
// v2.12.1: enderecos ja hookados (evita hookar duas vezes a mesma funcao quando OES/EXT/ANGLE/... apontam pro mesmo codigo)
static void* g_hooked[96]; static int g_hookedN = 0;
static bool alreadyHooked(void* t) { for (int i = 0; i < g_hookedN; i++) if (g_hooked[i] == t) return true; return false; }
static void markHooked(void* t) { if (g_hookedN < 96) g_hooked[g_hookedN++] = t; }

template <class F> static void hookProc(const char* name, F detour, F* orig) {
    void* t = (void*)eglGetProcAddress(name);
    if (!t) { LOGI("sem %s", name); return; }
    markHooked(t);
    LOGI("hook: %s @%p ...", name, t);          // v2.12.5: logado ANTES do hook (se crashar, o ultimo nome do arquivo e o culpado)
    int r = pl::memory::hook(t, (void*)detour, (void**)orig, pl::memory::HookPriority::Normal);
    LOGI("hook: %s ret=%d", name, r);
}

// ---------------- HOOKS SUBSTITUTOS (v2.12.1; reescritos na v2.12.3) ----------------
// Aparelhos/drivers que nao usam as funcoes GL/EGL hookadas acima chamam as variantes de extensao (GL_OES_framebuffer_object, EXT_multisampled_render_to_texture,
// ANGLE/EXT/NV_draw_instanced, EXT_base_instance, EXT/OES_draw_elements_base_vertex, EXT_separate_shader_objects, EGL_KHR/EXT_swap_buffers_with_damage...).
// Sem hook nelas o mod nao acompanha os FBOs, nao conta draws e/ou nunca ve o fim do quadro. Cada substituto roda a MESMA logica do hook normal.
// v2.12.3: na v2.12.1 o mod perguntava por ~85 nomes ao eglGetProcAddress ja no carregamento e hookava (inline) o endereco de cada um. No Android a libEGL entrega, para extensoes, "forwarders"
//   de uma tabela de tamanho FIXO (gExtensionForwarders), consumida a cada nome pedido, e esses stubs sao minusculos (um hook inline pode atingir o vizinho). Agora o mod NAO pergunta nada:
//   ele intercepta o proprio eglGetProcAddress e, quando o JOGO pede uma dessas funcoes, devolve um detour (sem remendar codigo) que chama a funcao real. So o que o jogo realmente usa consome slot.
//   Os dois eglSwapBuffersWithDamage* (funcoes reais da libEGL, mapa estatico) continuam com hook inline. Cada alvo tem detour/original proprios; uma guarda por familia/thread evita contar duas vezes.
// Menu: "alt_hooks" liga/desliga tudo em tempo real (desligado = so repassa).
static const int FR_SLOTS = 6;     // alvos distintos por assinatura

template <class Impl, int Fam, class Sig, int N> struct Slot;
template <class Impl, int Fam, class R, class... A, int N>
struct Slot<Impl, Fam, R(A...), N> {
    static inline R (*orig)(A...) = nullptr;
    static R detour(A... a) {
        if (!g_optAltHooks || famBusy(Fam)) return orig(a...);
        FamScope sc(Fam);
        return Impl::run(orig, a...);
    }
};

// logica de cada familia (igual a dos hooks normais)
struct ImplDraw    { template <class F, class... A> static void run(F o, A... a) { if (!g_inside) countDraw(); o(a...); } };
struct ImplBind    { static void run(void (*o)(GLenum, GLuint), GLenum t, GLuint fb) { bindImpl(o, t, fb); } };
struct ImplFbTex   { template <class F, class... X> static void run(F o, GLenum t, GLenum att, GLenum tt, GLuint tex, GLint lv, X... x) { o(t, att, tt, tex, lv, x...); fbTex2DTrack(t, att, tt, tex, lv); } };   // X = samples (MSAA render-to-texture)
struct ImplFbRb    { static void run(void (*o)(GLenum, GLenum, GLenum, GLuint), GLenum t, GLenum att, GLenum rbt, GLuint rb) { o(t, att, rbt, rb); fbRbTrack(t, att, rbt, rb); } };
struct ImplDelFbo  { static void run(void (*o)(GLsizei, const GLuint*), GLsizei n, const GLuint* ids) { delFboPre(n, ids); o(n, ids); } };
struct ImplProgUni { static void run(void (*o)(GLuint, GLint, GLsizei, GLboolean, const GLfloat*), GLuint p, GLint l, GLsizei c, GLboolean t, const GLfloat* v) { uniPre(c, v); o(p, l, c, t, v); } };   // glProgramUniformMatrix4fv[EXT]
struct ImplDiscard { static void run(void (*o)(GLenum, GLsizei, const GLenum*), GLenum t, GLsizei n, const GLenum* a) { onInvalidate("glDiscardFramebufferEXT", t, n, a); if (maliSkipInvalidate("glDiscardFramebufferEXT", t)) return; o(t, n, a); } };   // v2.12.5: substitui o hook inline antigo
struct ImplSwap    { template <class F, class... X> static EGLBoolean run(F o, EGLDisplay d, EGLSurface s, X... x) { swapPre(); return o(d, s, x...); } };   // X = (rects, n) do WithDamage

template <class Impl, int Fam, class Sig, int... I>
static auto slotTable(std::integer_sequence<int, I...>) {
    using SP = std::pair<Sig*, Sig**>;
    return std::array<SP, sizeof...(I)>{ SP{ &Slot<Impl, Fam, Sig, I>::detour, &Slot<Impl, Fam, Sig, I>::orig }... };
}

// (1) interceptacao: devolve um detour no lugar do ponteiro real (sem tocar no codigo do driver)
template <class Impl, int Fam, class Sig>
static void* makeAlt(void* real) {
    static const auto tbl = slotTable<Impl, Fam, Sig>(std::make_integer_sequence<int, FR_SLOTS>{});
    static int used = 0;
    if (used >= FR_SLOTS) return real;
    auto sp = tbl[used++];
    *sp.second = (Sig*)real;
    return (void*)sp.first;
}
struct AltDef { const char* name; void* (*make)(void*); };
#define FR_ALT(NAME, IMPL, FAM, SIG) { NAME, &makeAlt<IMPL, FAM, SIG> }
static const AltDef kAlt[] = {
    // FBOs (OES_framebuffer_object / EXT_framebuffer_object, ES2 sem ES3)
    FR_ALT("glBindFramebufferOES",            ImplBind,   F_BIND,  void(GLenum, GLuint)),
    FR_ALT("glBindFramebufferEXT",            ImplBind,   F_BIND,  void(GLenum, GLuint)),
    FR_ALT("glFramebufferTexture2DOES",       ImplFbTex,  F_FBTEX, void(GLenum, GLenum, GLenum, GLuint, GLint)),
    FR_ALT("glFramebufferTexture2DEXT",       ImplFbTex,  F_FBTEX, void(GLenum, GLenum, GLenum, GLuint, GLint)),
    // EXT_multisampled_render_to_texture: anexa cor/profundidade com MSAA sem passar por glFramebufferTexture2D
    FR_ALT("glFramebufferTexture2DMultisampleEXT", ImplFbTex, F_FBTEX, void(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei)),
    FR_ALT("glFramebufferTexture2DMultisampleIMG", ImplFbTex, F_FBTEX, void(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei)),
    FR_ALT("glFramebufferRenderbufferOES",    ImplFbRb,   F_FBRB,  void(GLenum, GLenum, GLenum, GLuint)),
    FR_ALT("glFramebufferRenderbufferEXT",    ImplFbRb,   F_FBRB,  void(GLenum, GLenum, GLenum, GLuint)),
    FR_ALT("glDeleteFramebuffersOES",         ImplDelFbo, F_DEL,   void(GLsizei, const GLuint*)),
    FR_ALT("glDeleteFramebuffersEXT",         ImplDelFbo, F_DEL,   void(GLsizei, const GLuint*)),
    // contagem de draws
    FR_ALT("glDrawArraysInstancedEXT",        ImplDraw, F_DRAW, void(GLenum, GLint, GLsizei, GLsizei)),
    FR_ALT("glDrawArraysInstancedANGLE",      ImplDraw, F_DRAW, void(GLenum, GLint, GLsizei, GLsizei)),
    FR_ALT("glDrawArraysInstancedNV",         ImplDraw, F_DRAW, void(GLenum, GLint, GLsizei, GLsizei)),
    FR_ALT("glDrawElementsInstancedEXT",      ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei)),
    FR_ALT("glDrawElementsInstancedANGLE",    ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei)),
    FR_ALT("glDrawElementsInstancedNV",       ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei)),
    FR_ALT("glDrawRangeElements",             ImplDraw, F_DRAW, void(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*)),
    FR_ALT("glDrawRangeElementsEXT",          ImplDraw, F_DRAW, void(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*)),
    FR_ALT("glDrawElementsBaseVertex",        ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawElementsBaseVertexEXT",     ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawElementsBaseVertexOES",     ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawElementsInstancedBaseVertex",    ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei, GLint)),
    FR_ALT("glDrawElementsInstancedBaseVertexEXT", ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei, GLint)),
    FR_ALT("glDrawElementsInstancedBaseVertexOES", ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei, GLint)),
    FR_ALT("glDrawRangeElementsBaseVertex",        ImplDraw, F_DRAW, void(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawRangeElementsBaseVertexEXT",     ImplDraw, F_DRAW, void(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawRangeElementsBaseVertexOES",     ImplDraw, F_DRAW, void(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*, GLint)),
    FR_ALT("glDrawArraysInstancedBaseInstanceEXT", ImplDraw, F_DRAW, void(GLenum, GLint, GLsizei, GLsizei, GLuint)),
    FR_ALT("glDrawElementsInstancedBaseInstanceEXT",           ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei, GLuint)),
    FR_ALT("glDrawElementsInstancedBaseVertexBaseInstanceEXT", ImplDraw, F_DRAW, void(GLenum, GLsizei, GLenum, const void*, GLsizei, GLint, GLuint)),
    FR_ALT("glDrawArraysIndirect",            ImplDraw, F_DRAW, void(GLenum, const void*)),
    FR_ALT("glDrawElementsIndirect",          ImplDraw, F_DRAW, void(GLenum, GLenum, const void*)),
    FR_ALT("glMultiDrawArraysEXT",            ImplDraw, F_DRAW, void(GLenum, const GLint*, const GLsizei*, GLsizei)),
    FR_ALT("glMultiDrawElementsEXT",          ImplDraw, F_DRAW, void(GLenum, const GLsizei*, GLenum, const void* const*, GLsizei)),
    // matrizes de camera (projecao/view) em drivers que usam program pipelines
    FR_ALT("glDiscardFramebufferEXT",         ImplDiscard, F_INVAL, void(GLenum, GLsizei, const GLenum*)),
    FR_ALT("glProgramUniformMatrix4fv",       ImplProgUni, F_UNIF, void(GLuint, GLint, GLsizei, GLboolean, const GLfloat*)),
    FR_ALT("glProgramUniformMatrix4fvEXT",    ImplProgUni, F_UNIF, void(GLuint, GLint, GLsizei, GLboolean, const GLfloat*)),
};
#undef FR_ALT

typedef void (*GlProc)();
static GlProc (*o_getProc)(const char*) = nullptr;
static std::mutex g_altMx;
static std::unordered_map<void*, void*> g_altByReal;     // ponteiro real -> detour (o mesmo nome pedido varias vezes nao gasta outro slot)
static GlProc d_getProc(const char* name) {
    GlProc real = o_getProc(name);
    if (!real || !name || !g_optAltHooks || name[0] != 'g' || name[1] != 'l') return real;
    for (const AltDef& a : kAlt) {
        if (strcmp(a.name, name) != 0) continue;
        std::lock_guard<std::mutex> lk(g_altMx);
        auto it = g_altByReal.find((void*)real);
        if (it != g_altByReal.end()) return (GlProc)it->second;
        void* det = a.make((void*)real);
        g_altByReal[(void*)real] = det;
        LOGI("alt: %s interceptado%s", name, det == (void*)real ? " (sem slot livre)" : "");
        return (GlProc)det;
    }
    return real;
}

// (2) hook inline (so funcoes REAIS da libEGL: eglSwapBuffersWithDamageKHR/EXT)
template <class Impl, int Fam, class Sig>
static void inlineAlt(const char* name) {
    void* t = (void*)eglGetProcAddress(name);
    if (!t) return;                                  // aparelho sem essa extensao EGL
    if (alreadyHooked(t)) { LOGI("alt: %s ja coberto (mesmo endereco)", name); return; }
    static const auto tbl = slotTable<Impl, Fam, Sig>(std::make_integer_sequence<int, FR_SLOTS>{});
    static int used = 0;
    if (used >= FR_SLOTS) return;
    auto sp = tbl[used++];
    markHooked(t);
    LOGI("alt: hookando %s @%p ...", name, t);
    int r = pl::memory::hook(t, (void*)sp.first, (void**)sp.second, pl::memory::HookPriority::Normal);
    LOGI("alt: %s hookado (inline, ret=%d)", name, r);
}

static void installAltHooks() {
    inlineAlt<ImplSwap, F_SWAP, EGLBoolean(EGLDisplay, EGLSurface, EGLint*, EGLint)>("eglSwapBuffersWithDamageKHR");
    inlineAlt<ImplSwap, F_SWAP, EGLBoolean(EGLDisplay, EGLSurface, EGLint*, EGLint)>("eglSwapBuffersWithDamageEXT");
    // por ultimo: intercepta o eglGetProcAddress (a partir daqui o que o jogo pedir da tabela kAlt volta como detour)
    void* h = dlopen("libEGL.so", RTLD_NOW | RTLD_NOLOAD); if (!h) h = dlopen("libEGL.so", RTLD_NOW);
    void* gp = h ? dlsym(h, "eglGetProcAddress") : nullptr;
    if (!gp) { LOGI("alt: eglGetProcAddress nao encontrado, so os hooks de swap"); return; }
    markHooked(gp);
    LOGI("alt: hookando eglGetProcAddress @%p ...", gp);
    int r = pl::memory::hook(gp, (void*)d_getProc, (void**)&o_getProc, pl::memory::HookPriority::Normal);
    LOGI("alt: eglGetProcAddress interceptado (ret=%d), %d funcoes na tabela", r, (int)(sizeof kAlt / sizeof kAlt[0]));
}

static void install() {
    if (g_installed) return;
    g_installed = true;
    hookProc("glBindFramebuffer", d_bind, &o_bind);
    hookProc("glFramebufferTexture2D", d_fbTex2D, &o_fbTex2D);
    hookProc("glFramebufferRenderbuffer", d_fbRb, &o_fbRb);
    hookProc("glDeleteFramebuffers", d_delFbo, &o_delFbo);
    hookProc("glDrawElements", d_drawElems, &o_drawElems);
    hookProc("glDrawArrays", d_drawArrays, &o_drawArrays);
    hookProc("glDrawElementsInstanced", d_drawElemsInst, &o_drawElemsInst);
    hookProc("glDrawArraysInstanced", d_drawArraysInst, &o_drawArraysInst);
    hookProc("glInvalidateFramebuffer", d_invalidate, &o_invalidate);
    // v2.12.5: glDiscardFramebufferEXT NAO e mais hookado inline (e um stub de extensao da libEGL; risco de crash). Em ES3 o jogo usa glInvalidateFramebuffer;
    //   se algum aparelho ainda chamar a extensao, ela entra pela interceptacao do eglGetProcAddress (tabela kAlt).
    hookProc("glClear", d_clear, &o_clear);
    hookProc("glClearBufferfi", d_clearFi, &o_clearFi);
    hookProc("glClearBufferfv", d_clearFv, &o_clearFv);
    hookProc("glDisable", d_disable, &o_disable);
    hookProc("glEnable", d_enable, &o_enable);
    hookProc("glUniformMatrix4fv", d_uniMat4, &o_uniMat4);
    hookProc("eglSwapBuffers", d_swap, &o_swap);
    installAltHooks();   // v2.12.1: variantes OES/EXT/ANGLE/NV/IMG/KHR p/ aparelhos sem os hooks normais
    LOGI("FloorReflect 2.14.0 instalado (so reflexo da agua)");
}

// ---------------- menu (pl::modmenu) ----------------
// Presets controlam só os parâmetros de QUALIDADE/DESEMPENHO (passos, tamanho do passo, espessura,
// preenchimento de folhas, teste de planaridade). Os de APARÊNCIA (força, refletividade, céu) valem em todos.
struct Preset { int steps; float stepLen; float thickness; int leaf; int planar; int res; };   // res: resolucao do reflexo (%); -1 = usa o ajuste do menu
static const Preset kPresets[3] = {
    /* 0 Desempenho */ { 12, 0.45f, 1.20f, 0, 0, 25 },
    /* 1 Balanceado */ { 24, 0.18f, 0.90f, 0, 4, -1 },
    /* 2 Qualidade  */ { 40, 0.08f, 0.80f, 0, 4, -1 },
};
// v1.9.0: presets de nuvens. Cobertura calibrada (simulando o algoritmo com a textura) para todos parecerem com o Ultra (=valores originais
// do pacote Bicubic: 10 camadas, densidade 1.8), variando so o custo: camadas x oitavas = leituras de textura por pixel de ceu.
struct CloudPreset { int layers; float dens, scale, speed, bright; int oct; };
static const CloudPreset kCloudPresets[5] = {
    /* 0 Desligado  */ { 0,  1.12f, 0.7f, 1.0f, 1.5f, 1 },
    /* 1 Leve       */ { 3,  1.03f, 0.7f, 1.0f, 1.5f, 2 },   //  ~3-6 leituras/pixel (POM)
    /* 2 Balanceado */ { 5,  1.10f, 0.7f, 1.0f, 1.5f, 3 },   // ~5-15
    /* 3 Qualidade  */ { 7,  1.12f, 0.7f, 1.0f, 1.5f, 4 },   // ~7-28 (+auto-sombra)
    /* 4 Ultra      */ { 10, 1.12f, 0.7f, 1.0f, 1.5f, 4 },   // ~10-40 (+auto-sombra)
};
struct Settings {
    int preset = 1; bool custom = false;
    int strength = 100, refl = 33, sky = 100;                 // aparência (%)
    int steps = 24; float stepLen = 0.18f; float thickness = 0.9f; bool leaf = false; int planar = 4;   // manual
    int fres = 50;                                            // v1.8.1: expoente do Fresnel (x0.1)
    int probe = 80;                                           // v1.8.0: probe por direcao (%)
    int cloud = 4, cloudCover = 82, cloudScale = 7, cloudSpeed = 10, cloudBright = 15;   // nuvens MANUAIS (camadas; cobertura %; x0.1 nos demais)
    int cloudPreset = 2; bool cloudCustom = false; int cloudSky = 100; int cloudOct = 4;   // v1.9.0: preset de nuvens, manual, opacidade no ceu visivel (%), oitavas
    int cloudStyle = 1; int water = 100; int waterClear = 100; int waterTint = 50; int waterFres = 0;                      // v2.1.0: estilo das nuvens (0 POM, 1 blocos); agua Skywater (%)
    int sun = 100, sunSize = 15, sunAz = 35, sunEl = 42, sunWater = 100, sunGround = 60; bool sunNight = true; int waterSub = 1; bool sunFollow = true; int sunAxis = 0;   // v2.3.0: sol proprio (brilho %, raio x0.01, graus) e deteccao de submersao
    int edge = 0;                                             // v1.7.0: reflexo da borda de cima (%)
    int env = 70;                                             // v1.6.3: ambiente aprendido quando o raio sai da tela (%)
    int leafTol = 25;                                         // v1.6.1: tolerancia de folhas (x0.1 bloco), vale em todos os presets
    int dimMode = 0, dimGap = 20;                             // v2.8.0: sol/nuvens por dimensao (0 auto | 1 sempre ligado | 2 sempre desligado) e tela de carregamento minima (x0.1 s)
    int bh = 100, bhSize = 120, bhAz = 200, bhEl = 35, bhMode = 0;   // v2.9.0: buraco negro no End (brilho %, raio x0.01, graus, modo 0 End | 1 sem sol | 2 sempre)
    int bhSizePerf = 45, bhRefl = 60;   // v2.9.2: tamanho do buraco negro no preset Desempenho, reflexo (%)
    int godStr = 60, godTaps = 20, godRes = 25;   // v2.12.0: god rays (forca %, passos, resolucao % da tela por eixo)
    int rainSens = 50;   // v2.11.1: sensibilidade da deteccao de chuva (1..100)
    int rainMode = 1, rainStr = 100;   // v2.11.0: respingos de chuva (0 desliga | 1 auto | 2 sempre; forca %)
    int skyBox = 100, stars = 6, starsBright = 100;   // v2.10.0: skybox de espaco no End (%), estrelas cadentes (quantidade 0..10, brilho %)
    int resScale = 50, maxDist = 0;                           // v2.7.0: resolucao do reflexo (% da tela; 100 = cheia) e distancia maxima (blocos; 0 = sem limite)
};
static Settings g_set;
static Settings g_snap;                          // v2.12.6: ajustes de quando o jogo abriu (botao Undo)
static bool g_snapMali = true, g_snapAlt = true;
static const char* kBtnUndo  = "floorreflect.undo";
static const char* kBtnReset = "floorreflect.reset";
static bool g_buttonsRegistered = false;
static const char* kModuleId = "floorreflect.main";
static bool g_menuRegistered = false;

static void applySettings() {
    Preset p;
    if (g_set.custom) p = { g_set.steps, g_set.stepLen, g_set.thickness, g_set.leaf ? 1 : 0, g_set.planar, -1 };
    else p = kPresets[std::clamp(g_set.preset, 0, 2)];
    FR_STEPS = p.steps; FR_STEP_LEN = p.stepLen; FR_THICKNESS = p.thickness; FR_LEAF_FILL = p.leaf;
    FR_STRENGTH = g_set.strength / 100.0f; FR_F0 = g_set.refl / 100.0f * 0.60f; FR_SKY_STRENGTH = g_set.sky / 100.0f;
    FR_ENV_MIX = g_set.env / 100.0f; FR_EDGE_MIX = g_set.edge / 100.0f; FR_PROBE_MIX = g_set.probe / 100.0f; FR_FRES_POW = g_set.fres / 10.0f;
    FR_SUN_BRIGHT = std::clamp(g_set.sun, 0, 200) / 100.0f; FR_SUN_SIZE = std::clamp(g_set.sunSize, 6, 60) / 100.0f;
    FR_SUN_AZ = (float)g_set.sunAz * 3.14159265f / 180.0f; FR_SUN_EL = (float)std::clamp(g_set.sunEl, 5, 85) * 3.14159265f / 180.0f;
    FR_SUN_WATER = std::clamp(g_set.sunWater, 0, 100) / 100.0f; FR_SUN_GROUND = std::clamp(g_set.sunGround, 0, 100) / 100.0f;
    FR_SUN_NIGHT = g_set.sunNight ? 1 : 0; FR_SUB_MODE = std::clamp(g_set.waterSub, 0, 1);
    FR_SUN_FOLLOW = g_set.sunFollow ? 1 : 0; FR_SUN_AXIS = (float)g_set.sunAxis * 3.14159265f / 180.0f;
    FR_BH_BRIGHT = std::clamp(g_set.bh, 0, 200) / 100.0f; FR_BH_SIZE = std::clamp((!g_set.custom && g_set.preset == 0) ? g_set.bhSizePerf : g_set.bhSize, 10, 120) / 100.0f;   // v2.9.0 (v2.9.2: no preset Desempenho usa bh_size_perf)
    FR_BH_REFL = std::clamp(g_set.bhRefl, 0, 100) / 100.0f; FR_SPACE_STR = std::clamp(g_set.skyBox, 0, 100) / 100.0f; FR_STAR_N = std::clamp(g_set.stars, 0, 10); FR_STAR_BRIGHT = std::clamp(g_set.starsBright, 0, 200) / 100.0f;   // v2.10.0
    FR_RAIN_MODE = std::clamp(g_set.rainMode, 0, 2); FR_RAIN_STR = std::clamp(g_set.rainStr, 0, 200) / 100.0f; FR_RAIN_SENS = std::clamp(g_set.rainSens, 1, 100);   // v2.11.0/2.11.1
    FR_GOD_STR = std::clamp(g_set.godStr, 0, 100) / 100.0f; FR_GOD_TAPS = std::clamp(g_set.godTaps, 8, 48); FR_GOD_RES = std::clamp(g_set.godRes, 15, 50) / 100.0f;   // v2.12.0
    FR_BH_AZ = (float)g_set.bhAz * 3.14159265f / 180.0f; FR_BH_EL = (float)std::clamp(g_set.bhEl, 5, 85) * 3.14159265f / 180.0f; FR_BH_MODE = std::clamp(g_set.bhMode, 0, 2);
    FR_RES_SCALE = std::clamp(p.res >= 0 ? p.res : g_set.resScale, 25, 100) / 100.0f; FR_MAX_DIST = (float)std::clamp(g_set.maxDist, 0, 512);   // v2.7.0
    FR_DIM_MODE = std::clamp(g_set.dimMode, 0, 2); FR_DIM_GAP = std::clamp(g_set.dimGap, 10, 100) / 10.0f;   // v2.8.0
    g_cloudDirty = true;   // v2.5.0: qualquer ajuste refaz o cache das nuvens de uma vez
    {   // nuvens: preset (ou manual)
        CloudPreset c = g_set.cloudCustom
            ? CloudPreset{ g_set.cloud, 2.6f - g_set.cloudCover * 0.0187f, g_set.cloudScale / 10.0f, g_set.cloudSpeed / 10.0f, g_set.cloudBright / 10.0f, g_set.cloudOct }
            : kCloudPresets[std::clamp(g_set.cloudPreset, 0, 4)];
        FR_CLOUD_LAYERS = c.layers; FR_CLOUD_DENS = c.dens; FR_CLOUD_SCALE = c.scale; FR_CLOUD_SPEED = c.speed; FR_CLOUD_BRIGHT = c.bright;
        FR_CLOUD_OCT = std::clamp(c.oct, 1, 4); FR_CLOUD_SKY = g_set.cloudSky / 100.0f;
        FR_WATER = std::clamp(g_set.water, 0, 100) / 100.0f; FR_WATER_CLEAR = std::clamp(g_set.waterClear, 0, 100) / 100.0f; FR_WATER_TINT = std::clamp(g_set.waterTint, 0, 90) / 100.0f; FR_WATER_FRES = std::clamp(g_set.waterFres, 0, 100) / 100.0f;
    }
}

// pasta do mod = pasta onde está este .so (o nome da pasta é o id do mod)
static std::string modDir() {
    Dl_info di;
    if (!dladdr((void*)&modDir, &di) || !di.dli_fname) return {};
    std::string p = di.dli_fname; size_t sl = p.find_last_of('/');
    return sl == std::string::npos ? std::string() : p.substr(0, sl);
}
static std::string modIdFromDir() {
    std::string d = modDir(); size_t sl = d.find_last_of('/');
    return sl == std::string::npos ? d : d.substr(sl + 1);
}
static std::string settingsPath() {
    std::string d = modDir(); if (d.empty()) return {};
    d += "/config"; mkdir(d.c_str(), 0755);
    return d + "/settings.txt";
}
static bool parseBool(std::string_view v) {
    std::string t(v); for (auto& c : t) c = (char)std::tolower((unsigned char)c);
    return t == "1" || t == "true" || t == "on" || t == "yes";
}
static bool parseInt(std::string_view v, int lo, int hi, int& out) {
    std::string t(v); char* e = nullptr; long x = std::strtol(t.c_str(), &e, 10);
    if (e == t.c_str()) return false;
    out = (int)std::clamp<long>(x, lo, hi);
    return true;
}
static bool parseFloat(std::string_view v, float lo, float hi, float& out) {
    std::string t(v); char* e = nullptr; float x = std::strtof(t.c_str(), &e);
    if (e == t.c_str()) return false;
    out = std::clamp(x, lo, hi);
    return true;
}
// aplica uma chave do menu / do arquivo em g_set; devolve true se a chave existe
static bool setKey(std::string_view k, std::string_view v) {
    if (k == "preset")        { int x; if (parseInt(v, 0, 2, x)) g_set.preset = x; return true; }
    if (k == "custom")        { g_set.custom = parseBool(v); return true; }
    if (k == "strength")      { int x; if (parseInt(v, 0, 100, x)) g_set.strength = x; return true; }
    if (k == "reflectivity")  { int x; if (parseInt(v, 0, 100, x)) g_set.refl = x; return true; }
    if (k == "sky")           { int x; if (parseInt(v, 0, 100, x)) g_set.sky = x; return true; }
    if (k == "steps")         { int x; if (parseInt(v, 8, 48, x)) g_set.steps = x; return true; }
    if (k == "step_len")      { float x; if (parseFloat(v, 0.04f, 0.60f, x)) g_set.stepLen = x; return true; }
    if (k == "thickness")     { float x; if (parseFloat(v, 0.30f, 2.00f, x)) g_set.thickness = x; return true; }
    if (k == "leaf_fill")     { g_set.leaf = parseBool(v); return true; }
    if (k == "fres")          { int x; if (parseInt(v, 10, 60, x)) g_set.fres = x; return true; }
    if (k == "probe")         { int x; if (parseInt(v, 0, 100, x)) g_set.probe = x; return true; }
    if (k == "cloud")         { int x; if (parseInt(v, 1, 10, x)) g_set.cloud = x; return true; }
    if (k == "cloud_preset")  { int x; if (parseInt(v, 0, 4, x)) g_set.cloudPreset = x; return true; }
    if (k == "cloud_custom")  { g_set.cloudCustom = parseBool(v); return true; }
    if (k == "cloud_sky")     { int x; if (parseInt(v, 0, 100, x)) g_set.cloudSky = x; return true; }
    if (k == "cloud_oct")     { int x; if (parseInt(v, 1, 4, x)) g_set.cloudOct = x; return true; }
    if (k == "cloud_cover")   { int x; if (parseInt(v, 0, 100, x)) g_set.cloudCover = x; return true; }
    if (k == "cloud_scale")   { int x; if (parseInt(v, 2, 30, x)) g_set.cloudScale = x; return true; }
    if (k == "cloud_speed")   { int x; if (parseInt(v, 0, 50, x)) g_set.cloudSpeed = x; return true; }
    if (k == "cloud_bright")  { int x; if (parseInt(v, 5, 30, x)) g_set.cloudBright = x; return true; }
    if (k == "cloud_style")   { int x; if (parseInt(v, 0, 1, x)) g_set.cloudStyle = x; return true; }
    if (k == "water_clarity") { int x; if (parseInt(v, 0, 100, x)) g_set.waterClear = x; return true; }   // chave nova (a antiga "water_clear" salva valia 60)
    if (k == "water_tint")    { int x; if (parseInt(v, 0, 90, x)) g_set.waterTint = x; return true; }
    if (k == "water_fres")    { int x; if (parseInt(v, 0, 100, x)) g_set.waterFres = x; return true; }
    if (k == "water")         { int x; if (parseInt(v, 0, 100, x)) g_set.water = x; return true; }
    if (k == "sun")           { int x; if (parseInt(v, 0, 200, x)) g_set.sun = x; return true; }
    if (k == "sun_size")      { int x; if (parseInt(v, 6, 60, x)) g_set.sunSize = x; return true; }
    if (k == "sun_azim")      { int x; if (parseInt(v, 0, 359, x)) g_set.sunAz = x; return true; }
    if (k == "sun_elev")      { int x; if (parseInt(v, 5, 85, x)) g_set.sunEl = x; return true; }
    if (k == "sun_water")     { int x; if (parseInt(v, 0, 100, x)) g_set.sunWater = x; return true; }
    if (k == "sun_ground")    { int x; if (parseInt(v, 0, 100, x)) g_set.sunGround = x; return true; }
    if (k == "sun_night")     { g_set.sunNight = parseBool(v); return true; }
    if (k == "sun_follow")    { g_set.sunFollow = parseBool(v); return true; }
    if (k == "sun_axis")      { int x; if (parseInt(v, 0, 359, x)) g_set.sunAxis = x; return true; }
    if (k == "bh")            { int x; if (parseInt(v, 0, 200, x)) g_set.bh = x; return true; }
    if (k == "bh_size")       { int x; if (parseInt(v, 10, 120, x)) g_set.bhSize = x; return true; }
    if (k == "bh_azim")       { int x; if (parseInt(v, 0, 359, x)) g_set.bhAz = x; return true; }
    if (k == "bh_elev")       { int x; if (parseInt(v, 5, 85, x)) g_set.bhEl = x; return true; }
    if (k == "bh_mode")       { int x; if (parseInt(v, 0, 2, x)) g_set.bhMode = x; return true; }
    if (k == "bh_size_perf")  { int x; if (parseInt(v, 10, 120, x)) g_set.bhSizePerf = x; return true; }
    if (k == "bh_refl")       { int x; if (parseInt(v, 0, 100, x)) g_set.bhRefl = x; return true; }
    if (k == "end_fog" || k == "end_fog_dens") return true;   // v2.10.0: neblina removida; chaves antigas (settings salvos) sao ignoradas
    if (k == "rain_splash")     { int x; if (parseInt(v, 0, 2, x)) g_set.rainMode = x; return true; }
    if (k == "godrays")         { int x; if (parseInt(v, 0, 100, x)) g_set.godStr = x; return true; }
    if (k == "godrays_samples") { int x; if (parseInt(v, 8, 48, x)) g_set.godTaps = x; return true; }
    if (k == "godrays_res")     { int x; if (parseInt(v, 15, 50, x)) g_set.godRes = x; return true; }
    if (k == "rain_sens")       { int x; if (parseInt(v, 1, 100, x)) g_set.rainSens = x; return true; }
    if (k == "rain_splash_str") { int x; if (parseInt(v, 0, 200, x)) g_set.rainStr = x; return true; }
    if (k == "end_sky")       { int x; if (parseInt(v, 0, 100, x)) g_set.skyBox = x; return true; }
    if (k == "end_shooting")  { int x; if (parseInt(v, 0, 10, x)) g_set.stars = x; return true; }
    if (k == "end_shooting_bright") { int x; if (parseInt(v, 0, 200, x)) g_set.starsBright = x; return true; }
    if (k == "water_sub")     { int x; if (parseInt(v, 0, 1, x)) g_set.waterSub = x; return true; }
    if (k == "edge")          { int x; if (parseInt(v, 0, 100, x)) g_set.edge = x; return true; }
    if (k == "env")           { int x; if (parseInt(v, 0, 100, x)) g_set.env = x; return true; }
    if (k == "leaf_tol")      { int x; if (parseInt(v, 0, 50, x)) g_set.leafTol = x; return true; }
    if (k == "planar")        { int x; if (parseInt(v, 0, 8, x)) g_set.planar = x; return true; }
    if (k == "res_scale")     { int x; if (parseInt(v, 25, 100, x)) g_set.resScale = x; return true; }
    if (k == "max_dist")      { int x; if (parseInt(v, 0, 512, x)) g_set.maxDist = x; return true; }
    if (k == "wall")          return true;   // v2.14.0: removido (aceita arquivos de config antigos)
    if (k == "dim_mode")      { int x; if (parseInt(v, 0, 2, x)) g_set.dimMode = x; return true; }
    if (k == "dim_gap")       { int x; if (parseInt(v, 10, 100, x)) g_set.dimGap = x; return true; }
    if (k == "mali_fix")      { g_optMaliFix = parseBool(v); return true; }
    if (k == "alt_hooks")     { g_optAltHooks = parseBool(v); return true; }
    return false;
}
static void loadSettings() {
    std::string path = settingsPath(); if (path.empty()) return;
    FILE* f = fopen(path.c_str(), "r"); if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        std::string l = line; while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        size_t eq = l.find('='); if (eq == std::string::npos) continue;
        setKey(std::string_view(l).substr(0, eq), std::string_view(l).substr(eq + 1));
    }
    fclose(f);
}
static void saveSettings() {
    std::string path = settingsPath(); if (path.empty()) return;
    FILE* f = fopen(path.c_str(), "w"); if (!f) { LOGI("nao consegui salvar %s", path.c_str()); return; }
    fprintf(f, "preset=%d\ncustom=%d\nstrength=%d\nreflectivity=%d\nsky=%d\nsteps=%d\nstep_len=%.3f\nthickness=%.3f\nleaf_fill=%d\nplanar=%d\nleaf_tol=%d\nenv=%d\nedge=%d\nprobe=%d\nfres=%d\ncloud=%d\ncloud_cover=%d\ncloud_scale=%d\ncloud_speed=%d\ncloud_bright=%d\ncloud_preset=%d\ncloud_custom=%d\ncloud_sky=%d\ncloud_oct=%d\ncloud_style=%d\nwater=%d\nwater_clarity=%d\nwater_tint=%d\nwater_fres=%d\nsun=%d\nsun_size=%d\nsun_azim=%d\nsun_elev=%d\nsun_water=%d\nsun_ground=%d\nsun_night=%d\nwater_sub=%d\nsun_follow=%d\nsun_axis=%d\nres_scale=%d\nmax_dist=%d\ndim_mode=%d\ndim_gap=%d\nbh=%d\nbh_size=%d\nbh_azim=%d\nbh_elev=%d\nbh_mode=%d\nbh_size_perf=%d\nbh_refl=%d\nend_sky=%d\nend_shooting=%d\nend_shooting_bright=%d\nrain_splash=%d\nrain_splash_str=%d\nrain_sens=%d\ngodrays=%d\ngodrays_samples=%d\ngodrays_res=%d\n",
            g_set.preset, (int)g_set.custom, g_set.strength, g_set.refl, g_set.sky, g_set.steps, g_set.stepLen, g_set.thickness, (int)g_set.leaf, g_set.planar, g_set.leafTol, g_set.env, g_set.edge, g_set.probe, g_set.fres, g_set.cloud, g_set.cloudCover, g_set.cloudScale, g_set.cloudSpeed, g_set.cloudBright, g_set.cloudPreset, (int)g_set.cloudCustom, g_set.cloudSky, g_set.cloudOct, g_set.cloudStyle, g_set.water, g_set.waterClear, g_set.waterTint, g_set.waterFres, g_set.sun, g_set.sunSize, g_set.sunAz, g_set.sunEl, g_set.sunWater, g_set.sunGround, (int)g_set.sunNight, g_set.waterSub, (int)g_set.sunFollow, g_set.sunAxis, g_set.resScale, g_set.maxDist, g_set.dimMode, g_set.dimGap, g_set.bh, g_set.bhSize, g_set.bhAz, g_set.bhEl, g_set.bhMode, g_set.bhSizePerf, g_set.bhRefl, g_set.skyBox, g_set.stars, g_set.starsBright, g_set.rainMode, g_set.rainStr, g_set.rainSens, g_set.godStr, g_set.godTaps, g_set.godRes);
    fprintf(f, "mali_fix=%d\nalt_hooks=%d\n", (int)g_optMaliFix, (int)g_optAltHooks);
    fclose(f);
}

static void onMenuConfig(std::string_view /*moduleId*/, std::string_view key, std::string_view value) {
    bool known = setKey(key, value);
    LOGI("menu: %.*s = %.*s%s", (int)key.size(), key.data(), (int)value.size(), value.data(), known ? "" : "  (chave desconhecida)");
    if (!known) return;
    applySettings(); saveSettings();
    LOGI("aplicado: passos=%d passo=%.2f espessura=%.2f folhas(fill)=%d folhas(tol)=%.1f ambiente=%.2f borda=%.2f probe=%.2f fresnel=%.1f planar=%d forca=%.2f F0=%.2f ceu=%.2f",
         FR_STEPS, FR_STEP_LEN, FR_THICKNESS, FR_LEAF_FILL, FR_LEAF_TOL, FR_ENV_MIX, FR_EDGE_MIX, FR_PROBE_MIX, FR_FRES_POW, FR_PLANAR_PX, FR_STRENGTH, FR_F0, FR_SKY_STRENGTH);
}
// v2.12.6: callbacks dos botoes flutuantes. Rodam na thread de UI; so mexem em g_set/FR_* como o onMenuConfig ja faz.
static void onUndoButton(std::string_view, pl::modmenu::ButtonEvent, float) {
    g_set = g_snap; g_optMaliFix = g_snapMali; g_optAltHooks = g_snapAlt;
    applySettings(); saveSettings();
    LOGI("botao Undo: ajustes restaurados para o estado de quando o jogo abriu");
}
static void onResetButton(std::string_view, pl::modmenu::ButtonEvent, float) {
    g_set = Settings{}; g_optMaliFix = true; g_optAltHooks = true;
    applySettings(); saveSettings();
    LOGI("botao Reset: ajustes voltaram ao padrao de fabrica");
}
static void onMenuToggle(std::string_view /*moduleId*/, bool enabled) {
    g_enabled = enabled;
    LOGI("menu: modulo %s", enabled ? "ligado" : "desligado");
}

static std::string fmtF(float v) { char b[32]; snprintf(b, sizeof b, "%.2f", v); return b; }

static bool registerMenu() {
    if (g_menuRegistered) return true;
    loadSettings(); applySettings();
    g_snap = g_set; g_snapMali = g_optMaliFix; g_snapAlt = g_optAltHooks;   // v2.12.6: ponto de retorno do Undo
    using pl::modmenu::ConfigType;
    std::string id = modIdFromDir();
    bool ok = pl::modmenu::ModuleBuilder(kModuleId, "FloorReflect - Reflective Floor")
        .modId(id)
        .description("Screen-space floor reflections. Preset: 0 Performance, 1 Balanced, 2 Quality.")
        .defaultEnabled(true)
        .onToggle(onMenuToggle)
        .onConfigChanged(onMenuConfig)
        .config("preset", "Preset (0 Performance | 1 Balanced | 2 Quality)", ConfigType::SliderInt, std::to_string(g_set.preset), "0", "2")
        .config("custom", "Manual settings (ignores the preset)", ConfigType::Toggle, g_set.custom ? "true" : "false")
        .config("strength", "Reflection strength (%)", ConfigType::SliderInt, std::to_string(g_set.strength), "0", "100")
        .config("reflectivity", "Floor reflectivity (%)", ConfigType::SliderInt, std::to_string(g_set.refl), "0", "100")
        .config("sky", "Sky reflection (%)", ConfigType::SliderInt, std::to_string(g_set.sky), "0", "100")
        .config("res_scale", "Reflection resolution (% of screen; 50 = half, 100 = full; lower = lighter)", ConfigType::SliderInt, std::to_string(g_set.resScale), "25", "100")
        .config("max_dist", "Max reflection distance (blocks; 0 = unlimited; lower = lighter)", ConfigType::SliderInt, std::to_string(g_set.maxDist), "0", "512")
        .config("dim_mode", "Sun/Clouds per dimension (0 Auto | 1 Always on (Overworld) | 2 Always off (End/Nether))", ConfigType::SliderInt, std::to_string(g_set.dimMode), "0", "2")
        .config("dim_gap", "Dimension: minimum loading-screen time (s x0.1; 20 = 2 s; raise it if pausing/menus reset the sky, lower it if portals aren't detected)", ConfigType::SliderInt, std::to_string(g_set.dimGap), "10", "100")
        .config("water_clarity", "Water: transparency (%; 100 = no blue tint, shows the bottom texture)", ConfigType::SliderInt, std::to_string(g_set.waterClear), "0", "100")
        .config("water_tint", "Water: estimated blue opacity (%; raise if blue is left over, lower if the bottom turns dark/green)", ConfigType::SliderInt, std::to_string(g_set.waterTint), "0", "90")
        .config("water_fres", "Water: Fresnel (0 = strong reflection with clouds | 100 = grazing angles only)", ConfigType::SliderInt, std::to_string(g_set.waterFres), "0", "100")
        .config("water", "Water: sky/cloud reflection via Fresnel, no waves (%; 0 = off)", ConfigType::SliderInt, std::to_string(g_set.water), "0", "100")
        .config("sun", "Sun: brightness (%; 0 = disables the sun, its reflection and the floor one)", ConfigType::SliderInt, std::to_string(g_set.sun), "0", "200")
        .config("sun_follow", "Sun: follow the game time (you must see the vanilla sun once during the day; after that you can disable the vanilla one)", ConfigType::Toggle, g_set.sunFollow ? "true" : "false")
        .config("sun_axis", "Sun: path rotation (degrees; change only if the sun rises on the wrong side)", ConfigType::SliderInt, std::to_string(g_set.sunAxis), "0", "359")
        .config("sun_size", "Sun: size (radius x0.01; 20 ~ vanilla sun; also changes the water glint width and the floor spot)", ConfigType::SliderInt, std::to_string(g_set.sunSize), "6", "60")
        .config("sun_azim", "Sun: FIXED direction in the world (degrees; only applies with follow off)", ConfigType::SliderInt, std::to_string(g_set.sunAz), "0", "359")
        .config("sun_elev", "Sun: FIXED height in the sky (degrees; only applies with follow off)", ConfigType::SliderInt, std::to_string(g_set.sunEl), "5", "85")
        .config("sun_water", "Sun: water reflection (%; Mie glint with waves, stretches at sunset)", ConfigType::SliderInt, std::to_string(g_set.sunWater), "0", "100")
        .config("sun_ground", "Sun: floor spot (%; round and soft)", ConfigType::SliderInt, std::to_string(g_set.sunGround), "0", "100")
        .config("sun_night", "Sun: fades at night (follows the sky darkening)", ConfigType::Toggle, g_set.sunNight ? "true" : "false")
        .config("bh", "Black hole (End): brightness (%; 0 = off)", ConfigType::SliderInt, std::to_string(g_set.bh), "0", "200")
        .config("bh_mode", "Black hole: when it shows (0 detected End only | 1 any sunless dimension if the End isn't detected | 2 always, for testing)", ConfigType::SliderInt, std::to_string(g_set.bhMode), "0", "2")
        .config("bh_size", "Black hole: size (radius x0.01 of the whole effect; the black shadow is ~30% of it)", ConfigType::SliderInt, std::to_string(g_set.bhSize), "10", "120")
        .config("bh_azim", "Black hole: FIXED direction in the world (degrees)", ConfigType::SliderInt, std::to_string(g_set.bhAz), "0", "359")
        .config("bh_elev", "Black hole: FIXED height in the sky (degrees)", ConfigType::SliderInt, std::to_string(g_set.bhEl), "5", "85")
        .config("bh_size_perf", "Black hole: size on the Performance preset (radius x0.01; other presets use bh_size)", ConfigType::SliderInt, std::to_string(g_set.bhSizePerf), "10", "120")
        .config("bh_refl", "Black hole: floor/water reflection (%; 0 = off)", ConfigType::SliderInt, std::to_string(g_set.bhRefl), "0", "100")
        .config("mali_fix", "Compatibility (Mali GPUs): skip glInvalidateFramebuffer in passes with no draws (Arm erratum 4312758). Turn off to test if it causes black blocks", ConfigType::Toggle, g_optMaliFix ? "true" : "false")
        .config("alt_hooks", "Compatibility: substitute hooks (OES/EXT/ANGLE variants, swap with damage). Turn off to test if it causes black blocks", ConfigType::Toggle, g_optAltHooks ? "true" : "false")
        .config("godrays", "God rays: sunbeams (strength %; 0 = off; needs the sun on, daytime in the Overworld)", ConfigType::SliderInt, std::to_string(g_set.godStr), "0", "100")
        .config("godrays_samples", "God rays: steps per pixel (8..48; fewer = lighter, grainier)", ConfigType::SliderInt, std::to_string(g_set.godTaps), "8", "48")
        .config("godrays_res", "God rays: resolution (% of screen per axis; 25 = 1/16 of the pixels; lower = lighter)", ConfigType::SliderInt, std::to_string(g_set.godRes), "15", "50")
        .config("rain_splash", "Rain: ground splashes (0 off | 1 auto: detects rain streaks in the sky | 2 always on, for testing)", ConfigType::SliderInt, std::to_string(g_set.rainMode), "0", "2")
        .config("rain_sens", "Rain: detection sensitivity from streaks in the sky (1..100; higher = triggers with fewer streaks)", ConfigType::SliderInt, std::to_string(g_set.rainSens), "1", "100")
        .config("rain_splash_str", "Rain: splash strength (%)", ConfigType::SliderInt, std::to_string(g_set.rainStr), "0", "200")
        .config("end_sky", "End: space skybox (purple nebula + stars; strength %; 0 = the game's original sky)", ConfigType::SliderInt, std::to_string(g_set.skyBox), "0", "100")
        .config("end_shooting", "End: shooting stars (how many at once; 0 = off)", ConfigType::SliderInt, std::to_string(g_set.stars), "0", "10")
        .config("end_shooting_bright", "End: shooting stars brightness (%)", ConfigType::SliderInt, std::to_string(g_set.starsBright), "0", "200")
        .config("water_sub", "Water: turn off reflections underwater (0 never | 1 on)", ConfigType::SliderInt, std::to_string(g_set.waterSub), "0", "1")
        .config("fres", "Fresnel: exponent (x0.1; lower = strong reflection up close)", ConfigType::SliderInt, std::to_string(g_set.fres), "10", "60")
        .config("cloud_preset", "Clouds: preset (0 Off | 1 Light | 2 Balanced | 3 Quality | 4 Ultra)", ConfigType::SliderInt, std::to_string(g_set.cloudPreset), "0", "4")
        .config("cloud_custom", "Clouds: manual settings (ignores the preset)", ConfigType::Toggle, g_set.cloudCustom ? "true" : "false")
        .config("cloud_sky", "Clouds in the visible sky (%; 0 = reflection only)", ConfigType::SliderInt, std::to_string(g_set.cloudSky), "0", "100")
        .config("cloud", "Clouds manual: POM steps (more = more accurate/heavier)", ConfigType::SliderInt, std::to_string(g_set.cloud), "1", "10", "cloud_custom")
        .config("cloud_cover", "Clouds manual: coverage (%; higher = MORE clouds)", ConfigType::SliderInt, std::to_string(g_set.cloudCover), "0", "100", "cloud_custom")
        .config("cloud_oct", "Clouds manual: detail octaves (fewer = lighter)", ConfigType::SliderInt, std::to_string(g_set.cloudOct), "1", "4", "cloud_custom")
        .config("cloud_scale", "Clouds manual: size (x0.1; higher = smaller clouds)", ConfigType::SliderInt, std::to_string(g_set.cloudScale), "2", "30", "cloud_custom")
        .config("cloud_speed", "Clouds manual: wind speed (x0.1)", ConfigType::SliderInt, std::to_string(g_set.cloudSpeed), "0", "50", "cloud_custom")
        .config("cloud_bright", "Clouds manual: brightness (x0.1)", ConfigType::SliderInt, std::to_string(g_set.cloudBright), "5", "30", "cloud_custom")
        .config("probe", "Probe: remember canopy/sky per direction (%)", ConfigType::SliderInt, std::to_string(g_set.probe), "0", "100")
        .config("edge", "Edge: canopy/sky at the top of the screen (%)", ConfigType::SliderInt, std::to_string(g_set.edge), "0", "100")
        .config("env", "Ambient: canopy/sky off-screen (%)", ConfigType::SliderInt, std::to_string(g_set.env), "0", "100")
        .config("steps", "Manual: ray steps", ConfigType::SliderInt, std::to_string(g_set.steps), "8", "48", "custom")
        .config("step_len", "Manual: first step size", ConfigType::SliderFloat, fmtF(g_set.stepLen), "0.04", "0.60", "custom")
        .config("thickness", "Manual: thickness", ConfigType::SliderFloat, fmtF(g_set.thickness), "0.30", "2.00", "custom")
        .config("leaf_fill", "Manual: fill leaf holes (pre-pass, heavy)", ConfigType::Toggle, g_set.leaf ? "true" : "false", "", "", "custom")
        .registerModule();
    if (ok && !g_buttonsRegistered) {   // v2.12.6: botoes flutuantes Undo / Reset (ligados ao modulo)
        bool b1 = pl::modmenu::ButtonBuilder(kBtnUndo, "FloorReflect - Undo")
            .modId(id).moduleId(kModuleId).label("Undo").androidKeyCode(0)
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .onEvent(onUndoButton).registerButton();
        bool b2 = pl::modmenu::ButtonBuilder(kBtnReset, "FloorReflect - Reset")
            .modId(id).moduleId(kModuleId).label("Reset").androidKeyCode(0)
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .onEvent(onResetButton).registerButton();
        g_buttonsRegistered = b1 || b2;
        LOGI("botoes registrados: undo=%d reset=%d", (int)b1, (int)b2);
    }
    g_menuRegistered = ok;
    LOGI("menu registrado=%d id='%s' preset=%d custom=%d", (int)ok, id.c_str(), g_set.preset, (int)g_set.custom);
    return ok;
}
static void unregisterMenu() {
    if (!g_menuRegistered) return;
    if (g_buttonsRegistered) { pl::modmenu::unregisterButton(kBtnUndo); pl::modmenu::unregisterButton(kBtnReset); g_buttonsRegistered = false; }
    pl::modmenu::unregisterModule(kModuleId);
    g_menuRegistered = false;
}

// ---------------- registro no preloader ----------------
// Layout copiado do DynamicShadows: { objeto, load, enable, disable, unload, int = -1 }.
// (confirmado desmontando o DynamicShadows: o 3o e o 4o callbacks chamam unregisterModule/unhook.)
struct ModObj {};
static ModObj g_mod;
static bool cbLoad(void*)    { install(); return true; }
static bool cbEnable(void*)  { install(); g_enabled = true; registerMenu(); return true; }
static bool cbDisable(void*) { g_enabled = false; unregisterMenu(); return true; }
static bool cbUnload(void*)  { g_enabled = false; unregisterMenu(); return true; }
struct ModRegistration { void* self; bool (*c0)(void*); bool (*c1)(void*); bool (*c2)(void*); bool (*c3)(void*); int tail; };
static ModRegistration g_reg = { &g_mod, cbLoad, cbEnable, cbDisable, cbUnload, -1 };

extern "C" __attribute__((visibility("default"))) ModRegistration* PLGetModRegistration() { return &g_reg; }
