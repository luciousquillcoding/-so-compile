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
    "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"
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
    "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"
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
    "VPWlRPTE1RWGFseISSkoR2aFtPRT05OT1FT1todoSLhoOCg4WDdGVXSj40LSw
