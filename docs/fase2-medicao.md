# Fase 2 da auditoria: o que a carga mede

Registro dos resultados da seção 2 de [`AUDITORIA_TCC.md`](../AUDITORIA_TCC.md) ("O que a carga mede"): o que foi implementado, o que foi verificado, o que foi encontrado e o que continua pendente.

Nenhuma campanha de desempenho foi executada para o TCC. Os tempos abaixo são de execuções curtas de verificação, em um host de 14 CPUs, e servem para validar a instrumentação, não para concluir sobre desempenho.

## 0. Migração para Freyr v0.44.0

As medições anteriores usavam Freyr v0.26.0 e flecs v4.1.5. Esta seção registra a migração e a nova baseline. Os números das seções 2 e 3 foram substituídos pelos desta execução.

**Versões e requisitos**

- Freyr v0.44.0 (exige C++26 com reflexão: GCC ≥ 16 ou Clang ≥ 22, CMake ≥ 3.29). Testado com GCC 16.2.1 e CMake 4.5.1.
- flecs v4.2.0. Atualização forçada pelo requisito de C++26: com flecs v4.1.5 (e v4.1.6), a reflexão de enums em `enum.hpp` falha sob GCC 16 em C++26. Verificado isoladamente, com os mesmos flags do alvo.
- perfetto: o Freyr v0.44 encapsula o perfetto na própria biblioteca. Os alvos `*_profile` incluem `<perfetto.h>` explicitamente. Nomes de evento dinâmicos em `divisao_carga_trabalho` usam `perfetto::DynamicString`.

**Mudanças de API**

| v0.26 | v0.44 |
|---|---|
| `fr::Scene`, `Ref<T>` | `fr::Registry`, `skr::Arc<T>` |
| componentes com `: fr::Component` | componentes são structs simples (a base foi removida) |
| `WithMaxEntities` | removido (não há limite de entidades) |
| `Query::Each/EachAsync<Ts...>` | `Mutation::Each/EachAsync` (tipos deduzidos da lambda), ou `Query::ForEachChunk/ForEachChunkAsync` |
| `System(scene)`, `mScene` | `System(registry)`, `mRegistry` |

**Mudança de semântica (importante para as comparações)**

O `Each` do v0.26 não marcava mudanças de componente. O `Mutation::Each` do v0.44 marca cada entidade processada. Por isso:

- Os callbacks **somente de leitura** (construção e consulta espaciais, travessias) usam `Query::ForEachChunk` e `ForEachChunkAsync`, que não marcam mudanças e são equivalentes ao `Each` e ao `EachAsync` antigos.
- Os callbacks de **escrita** (movimento nos benchmarks de iteração `ECS_Iteracao_Freyr*`) continuam em `Mutation`, que é o único caminho público de escrita no v0.44. Esse custo de marcação está incluído nos tempos do Freyr nesses benchmarks e **não foi medido separadamente**. Ao comparar esses benchmarks com EnTT e Flecs, isso precisa ser considerado.

**Verificação após a migração**

- `build/verificacao`: passa (Release).
- Matriz espacial (uniforme, vizinhos e agrupado, com 1 e 2 arquétipos, N = 16, 128, 1 000 e 10 900): todas as configurações `OK`. Pares iguais entre concorrentes e referência; inserções e consultas iguais a N.
- `ECS_Particionamento_Freyr_Assinc`: contagens exatas (1 000 de 1 000 inserções e consultas) em todas as configurações, e em 30 de 30 repetições em N = 10 900 vizinhos. A anomalia da v0.26 não reapareceu, mas a causa não foi identificada (§3.1).
- Contagem de threads com `ECS_THREADS=4`: casos paralelos usam 4 threads de trabalho; casos sequenciais usam 1.
- ThreadSanitizer (Debug, `-fsanitize=thread`): `verificacao` sem alertas. `ECS_Particionamento_*` do Freyr e do EnTT sem alertas. **34 alertas nos casos `ECS_Iteracao_Flecs_Multi` e `ECS_Travessia_Flecs_Multi`, todos dentro do código do flecs 4.2.0**. Não é possível dizer se o flecs 4.1.5 tinha o mesmo alerta, porque ele não compila sob C++26. Pendente.
- AddressSanitizer (com detecção de vazamentos): `verificacao` e `ECS_Particionamento_*` em N = 16, 128 e 1 000, cenas vizinhos e agrupado, sem erros. O teste espacial foi reduzido e não cobriu N = 10 900.
- `freyr_parallel` (bevy-freyr, 10 M entidades, 1 000 quadros): executa até o fim (exit 0, cerca de 58 s).

**Redução do tempo de coleta (PLANO_REDUCAO_COLETA.md)**

- `ITERACOES` (padrão **100** desde a validação parcial abaixo; 1 000 é o valor anterior) controla as iterações internas de `ecs_iteracao_sequencial`, `ecs_iteracao_assincrona`, `update_method_dod` e `polimorfismo`. A mudança para 100 foi pedida antes de a validação pareada de 20 rodadas, e o critério de ±2% ainda não foi atendido por completo.
- Verificação de equivalência, caso `ECS_Iteracao_*/4000000` (sequencial), 3 repetições: Freyr 47,10 ms com 30 iterações contra 47,19 ms com 1 000 (+0,2%); EnTT 18,65 contra 18,51 ms (−0,7%). Dentro da margem de ±2% do plano, mas a amostra é pequena. 30 é candidato, não valor definitivo.
- O benchmark espacial já usa `UseRealTime()` e cache de cenas. A duração é controlada por `--benchmark_min_time`.

**Validação do ITERACOES=30 (protocolo §4 do plano, `tests/validar_iteracoes.py`)**: 10 rodadas independentes, um processo por caso e protocolo, ordem sorteada por rodada, razão pareada por rodada e IC de 95% por bootstrap. Casos: Freyr, EnTT e Flecs em 4 M, no executável sequencial.

| Caso | Mediana 30 ÷ 1000 | IC 95% | CV (30) | CV (1000) |
|---|---:|---:|---:|---:|
| Freyr (4 M, chunk 4096) | 1,003 | [0,942; 1,046] | 6,0% | 7,2% |
| EnTT (4 M) | 0,996 | [0,920; 1,115] | 12,5% | 8,3% |
| Flecs (4 M) | 1,018 | [0,971; 1,365] | 25,2% | 8,0% |

As medianas ficam dentro de ±2%, mas os intervalos não. **ITERACOES=30 não está validado**: o protocolo curto é mais disperso (picos de 25% no Flecs), e não há viés sistemático que justifique adotá-lo. Para atingir ±2% com 30 iterações seriam necessárias centenas de rodadas no Flecs. O valor 100 foi adotado como padrão (ver abaixo).

**ITERACOES=100 (protocolo pareado, 10 rodadas, `tests/validar_iteracoes.py --curto 100`)**:

| Caso | Mediana 100 ÷ 1000 | IC 95% | Dentro ±2% |
|---|---:|---:|---|
| Freyr (4 M) | 0,999 | [0,989; 1,003] | sim |
| EnTT (4 M) | 0,990 | [0,974; 1,000] | não (limite inferior 0,974) |
| Flecs (4 M) | 1,001 | [0,983; 1,026] | não (limite superior 1,026) |
| Ganho relativo Freyr/EnTT | 1,012 | [0,994; 1,025] | não |

Com 100, as medianas ficam muito próximas de 1, e o Freyr passa. EnTT e Flecs saem da margem só por pouco, e o IC ainda é amplo com 10 rodadas. Não é validado ainda. Mais rodadas (cerca de 20) devem fechar o intervalo.

**100 com 20 rodadas, sem pareamento** (contra os 1000 da validação pareada, 10 rodadas): CV de 21,6% (Freyr), 27,9% (EnTT) e 12,1% (Flecs), com 2 ou 3 rodadas por caso acima de 1,2× a mediana. Sem essas rodadas, o CV cai para 2,0%, 5,6% e 5,0%. Os picos coincidem com carga de outros processos no host (um aplicativo com 45% de CPU, navegadores e `clangd` ativos durante a coleta). A razão não pareada ficou em 1,09, 1,11 e 1,07, no sentido oposto ao do atalho anterior. Isso confirma que a comparação sem pareamento é dominada pela deriva e não serve para decidir. A decisão depende de validação pareada com o host sem carga.

**Atalho descartado**: comparar 100 com os 1000 armazenados de outra execução (sem pareamento) deu razões de 0,92 a 0,95, e isso era em grande parte deriva. Medindo o 1000 de novo, ele ficou 2 a 3% abaixo do armazenado. O atalho exagera o viés, por isso a validação precisa ser pareada.

**Variância entre execuções (ponto aberto)**

- O mesmo código do `ECS_Iteracao_Flecs_Multi` deu 5,94 ms e 2,09 ms em duas varreduras completas separadas.
- O caso `ECS_Particionamento_Freyr_Assinc` uniforme, N = 10 900, deu 15,2 ms em uma varredura completa. Em 8 repetições isoladas, deu entre 4,7 e 6,9 ms.

**Teste de isolamento (N = 10 900, vizinhos, 1 arquétipo, 5 rodadas, 3 repetições por processo):** `tests/coleta_isolada.py` roda um processo por caso e rodada, e o modo compartilhado roda todos os casos no mesmo processo, como antes. As duas formas deram medianas próximas e dispersão parecida:

| Caso | Mediana compartilhado (ms) | CV compartilhado | Mediana isolado (ms) | CV isolado |
|---|---:|---:|---:|---:|
| EnTT | 5,90 | 0,1% | 5,84 | 1,4% |
| Freyr síncrono | 5,87 | 1,1% | 5,73 | 1,5% |
| Flecs sequencial | 5,83 | 1,8% | 5,80 | 1,3% |
| Freyr assíncrono | 2,29 | 8,0% | 2,19 | 12,0% |
| Flecs multi | 1,89 | 2,2% | 1,96 | 3,4% |

Nesse cenário, **não reproduzi a variância grande** das varreduras anteriores (Flecs multi de 5,94 contra 2,09 ms). Isolar o processo não reduziu a dispersão. Não há causa demonstrada para aquela variação. Pode ter sido carga do host durante aquelas varreduras, mas não verifiquei. A correção anterior deste documento, que atribuía a variação a casos acumulados, não é sustentada por este teste.

O isolamento continua necessário para a campanha, por outra razão: impede que threads, memória e mundos de um caso afetem o seguinte, o que não foi medido aqui (ver §2.3). O Freyr assíncrono é o caso mais disperso nas duas formas (CV de 8% a 12%), e merece atenção antes de uma conclusão sobre ele.

## Resumo

| Item da auditoria | Situação | Seção |
|---|---|---|
| Densidade e colisões da carga espacial | Medido. A cena uniforme original quase não tem colisões. | §2.1 |
| Cena reprodutível, compartilhada, com hash | Implementado | §2.1 |
| Pares validados contra referência por força bruta | Implementado. Todos os concorrentes batem com a referência, exceto o Freyr assíncrono (§3.1). | §2.1 |
| Separar construção e consulta no tempo | Implementado (contadores `construcao_ms` e `consulta_ms`) | §2.2 |
| Travessia com consultas preparadas | Implementado (benchmarks `ECS_Travessia_*`) | §2.2 |
| Atualização completa | Implementado (benchmarks `ECS_Particionamento_*` e `ECS_Iteracao_Flecs*`) | §2.2 |
| Quantas threads realmente trabalham | Verificado por contagem de threads que executam callbacks | §2.3 |
| Orçamento fixo e igual entre concorrentes | Implementado (`ECS_THREADS`, aplicado a Freyr, Flecs e TBB) | §2.3 |
| Recursos entre casos (mundos, registros, arena) | Mundo Flecs corrigido. Processo por configuração **pendente**. | §2.3 |
| Populações pequenas | Implementado (16 e 128 entidades) | §2.4 |
| Múltiplos arquétipos | Implementado (`CENA_ARQUETIPOS=2`) | §2.4 |
| Cena com vizinhos conhecidos | Implementado (`CENA_MODO=vizinhos`) | §2.4 |
| Baixa seletividade | **Pendente**: a consulta atual casa 100% das entidades, e não há variante seletiva | §2.4 |
| Anomalia nos callbacks assíncronos do Freyr | Não reproduzida na v0.44 (contagens exatas). Causa na v0.26 não identificada. Resultados da v0.26 inválidos. | §3.1 |

## 2.1 Densidade e cenas

### Expectativa da auditoria

Com 100 mil centros uniformes em um cubo de aresta 200 mil e raios de 5 a 15, o número esperado de pares em colisão é no máximo

    (100000 × 99999 / 2) × (4π × 30³ / 3) / 200000³ ≈ 0,071

Ou seja, a carga original é quase só de consultas vazias. Em N = 1 000 a expectativa é de cerca de 7·10⁻⁶ pares.

### Modos de cena

Variáveis de ambiente, todas opcionais:

| Variável | Valores | Efeito |
|---|---|---|
| `CENA_MODO` | `uniforme` (padrão), `densidade`, `agrupado`, `vizinhos` | Distribuição dos centros |
| `CENA_SIGMA` | número (padrão 1000) | Desvio dos aglomerados em `agrupado` |
| `CENA_SEMENTE` | número (padrão 42) | Semente |
| `CENA_ARQUETIPOS` | `1` (padrão) ou `2` | Com 2, metade das entidades recebe o componente `Marcador` |
| `ECS_THREADS` | número | Orçamento de threads de trabalho (§2.3) |
| `CONTAR_THREADS` | `1` ou `0` | Registra as threads que executam callbacks (usa um mutex por chamada) |

- `uniforme`: domínio fixo de ±100 mil. Quase sem colisões.
- `densidade`: domínio cresce com N para densidade constante. Mesmo assim o número esperado de pares cresce com N.
- `agrupado`: 64 aglomerados gaussianos. Com σ = 50 há colisões reais.
- `vizinhos`: pares de esferas com centros a 0,8·(r₁ + r₂) um do outro, logo intersectantes. Com N par há exatamente N/2 pares intencionais. Os centros ficam a 50 unidades das bordas.

O hash FNV-1a da cena aparece no rótulo de cada caso. Os concorrentes de uma mesma condição recebem exatamente os mesmos registros, na mesma ordem.

### Validação

Execução com `--benchmark_filter` nos tamanhos 16, 128, 1 000 e 10 900 (`tests/validar_espacial.py`):

| Modo | Arquétipos | Pares (concorrentes) | Referência | Conhecidos |
|---|---|---|---|---|
| uniforme | 1 | 0 em todos | 0 | — |
| agrupado (σ = 50) | 1 e 2 | 49 e 6 156 em todos | igual | — |
| vizinhos | 1 | 8, 64, 500, 5 450 | 8, 64, 500, 5 450 | N/2 |
| vizinhos | 2 | 8, 64, 500, 5 450 | igual | N/2 |

Nos casos vizinhos, os concorrentes batem com a referência, exceto o Freyr assíncrono em N ≤ 1 000 (§3.1). Em N = 10 900 todos batem.

Além disso, `insercoes` e `consultas` devem ser iguais a N. Isso vale para todos os casos de construção e consulta. Os casos de travessia têm `insercoes = 0`, pois a árvore é construída antes do laço.

Testes do gerador em `tests/verificacao.cpp`: determinismo do hash, sensibilidade à semente, intervalo dos raios, concordância entre força bruta e contagem explícita em cena agrupada. Passam.

## 2.2 O que cada tempo mede

### Fases separadas

Cada caso publica dois tempos por iteração, medidos com `steady_clock` dentro do laço:

- `construcao_ms`: inserção de N entidades na octree.
- `consulta_ms`: consulta de N entidades.

O tempo total do registro (`real_time`, com `UseRealTime()`) é a atualização completa. Em todos os casos, `construcao_ms + consulta_ms` coincide com o tempo total, dentro do custo de medição.

### Duas medidas de consulta

- **Atualização completa**: `ECS_Particionamento_*` e `ECS_Iteracao_Flecs*`. Constrói e consulta a cada iteração.
- **Travessia com estrutura preparada**: `ECS_Travessia_*`. A octree é construída antes do laço, e só a consulta é medida.

### Tempos de verificação (N = 10 900, vizinhos, 1 arquétipo, 0,5 s por caso, v0.44)

Varredura completa com a configuração padrão. Tempos de parede (`UseRealTime`).

| Concorrente | Total (ms) | Construção (ms) | Consulta (ms) |
|---|---:|---:|---:|
| EnTT | 5,76 | 2,12 | 3,63 |
| Freyr síncrono | 5,48 | 2,01 | 3,47 |
| Flecs sequencial | 5,50 | 2,04 | 3,45 |
| EnTT + TBB | 1,87 | 1,16 | 0,71 |
| Freyr assíncrono | 2,35 | 1,36 | 0,99 |
| Flecs multi | 2,09 | 1,23 | 0,85 |
| *Travessia EnTT* | 3,63 | — | 3,63 |
| *Travessia Freyr (consulta reutilizada)* | 3,45 | — | 3,45 |
| *Travessia Flecs* | 3,46 | — | 3,46 |
| *Travessia EnTT + TBB* | 0,71 | — | 0,71 |
| *Travessia Flecs multi* | 0,83 | — | 0,83 |

Uniforme, 1 arquétipo, mesmo N: os totais ficaram entre 5,5 e 6,4 ms para os sequenciais, 1,8 a 2,2 ms para TBB e Flecs multi, e 2,1 a 2,2 ms para o Freyr assíncrono (um caso em 15 ms, ver "Variância" na seção 0). Com 2 arquétipos, Freyr e EnTT ficaram próximos (6,4 e 6,4 ms).

Observações:

- **Variância**: os valores acima vêm de uma única varredura. Em outra varredura, o Flecs multi mudou de 5,94 para 2,09 ms (ver Teste de isolamento na seção 0). Esse desvio não se reproduziu no teste de 5 rodadas, então ainda não há explicação. Reportar sempre mediana e CV de várias rodadas.
- **Freyr síncrono** é um laço de uma thread (§2.3). Sua fase de consulta é cerca de 3,5× a do Freyr assíncrono, por isso não é comparável com ele como se tivessem o mesmo paralelismo.
- **Iteração sequencial (não espacial)**: com 4 M de entidades e 4 096 por chunk, `ECS_Iteracao_Freyr` levou cerca de 47 ms por atualização e EnTT cerca de 18,5 ms. Essa diferença inclui o custo de marcação de mudança do `Mutation` (§0), que não foi isolado.

## 2.3 Recursos

### Orçamento

`ECS_THREADS` define o número de threads de trabalho de cada concorrente paralelo. O padrão é `hardware_concurrency - 1`, igual à configuração anterior do Freyr e do Flecs.

| Concorrente | Como o orçamento é aplicado |
|---|---|
| Freyr assíncrono | `WithThreadCount(orcamento)` |
| Flecs multi | `set_threads(orcamento)` |
| EnTT + TBB | `tbb::global_control(max_allowed_parallelism, orcamento)`, ativo durante o caso |
| Freyr síncrono, EnTT, Flecs sequencial | Uma thread, por definição (ver abaixo) |

Helper compartilhado: `src/Orcamento/OrcamentoThreads.hpp`. Também aplicado em `ecs_iteracao_assincrona.cpp`, que antes tinha Freyr com `hardware_concurrency` (14) e Flecs com 13.

### Quantas threads trabalham de fato

Contagem de threads distintas que executam callbacks de construção ou consulta (`CONTAR_THREADS=1`), N = 10 900, uniforme:

| Caso | Orçamento 2 | Orçamento 13 |
|---|---:|---:|
| Freyr síncrono | 1 | 1 |
| Flecs sequencial | 1 | 1 |
| EnTT (sequencial) | 1 | 1 |
| Freyr assíncrono | 2 | 13 |
| Flecs multi | 2 | 13 |
| EnTT + TBB | 2 | 13 |

Conclusões:

- O orçamento é respeitado: o número de threads que executam trabalho é igual ao orçamento, e a thread principal não executa callbacks nos casos Freyr e Flecs.
- **O Freyr síncrono (`Each`) não usa o orçamento**: ele roda inteiro na thread chamadora. Esse é o caso que mais distorce a comparação se não for identificado.
- A contagem de threads existentes (`threads_existentes`) cresce entre casos do mesmo processo (27 e 39 threads com orçamento 13, em vez de 14 a 27 por caso). As threads de casos anteriores continuam vivas. Isso exige processos separados por configuração (§2.3, pendente).

### Estado entre casos

- **Mundo Flecs**: corrigido. Cada Setup libera o mundo anterior (`delete flecsWorld`).
- **Registro EnTT**: liberado a cada Setup.
- **Aplicação Freyr**: substituída a cada Setup. Não verificado se toda a memória e as threads são devolvidas. A contagem de threads acima sugere que não.
- **Arena global**: mantém os blocos entre casos. `reset()` reutiliza memória, não libera.

**Pendente**: medir memória residente e threads por caso no modo isolado (o `tests/coleta_isolada.py` já separa os processos, mas não coleta essas métricas).

## 2.4 Generalização

Implementado:

- **Populações pequenas**: 16 e 128 entidades, além da faixa de 1 mil a 100 mil.
- **Múltiplos arquétipos**: `CENA_ARQUETIPOS=2` cria dois arquétipos no Freyr (com e sem `Marcador`), duas tabelas no Flecs e uma máscara distinta no EnTT. Os pares são idênticos aos do caso de um arquétipo (validação em §2.1), o que mostra que o casamento de arquétipos não perde entidades.
- **Vizinhos conhecidos**: `CENA_MODO=vizinhos`, com N/2 pares intencionais.

Pendente:

- **Baixa seletividade**: a consulta atual casa 100% das entidades, com um ou dois arquétipos. Uma variante seletiva exigiria um filtro sobre o componente `Marcador` (50% com dois arquétipos). Mas o filtro muda o conjunto de pares esperado, então precisa de definição própria antes de ser implementada.
- **Mudanças estruturais** e **declaração do bloco principal do Freyr**: não tratados. Hoje há 512 e 4 096 em `ecs_iteracao_sequencial.cpp` e 8 192 nos traces, sem decisão sobre qual é o principal.

## 3. Achados

### 3.1 Anomalia nos callbacks assíncronos do Freyr (não reproduzida na v0.44; causa não identificada)

**Estado na v0.44**: com a leitura por chunk, `ECS_Particionamento_Freyr_Assinc` deu contagens exatas em todas as configurações da matriz (§0) e em 30 de 30 repetições em N = 10 900 vizinhos. A causa da v0.26 não foi identificada, e a v0.44 reescreveu o sistema de threads. Não há confirmação de que a mudança de threads seja a causa. Os resultados da v0.26 abaixo permanecem inválidos.

**Histórico (v0.26)**:

Em `ECS_Particionamento_Freyr_Assinc`, o número de callbacks de construção e de consulta por iteração não é exatamente N. Medido nas execuções de validação (`insercoes`, média por iteração):

| N | Modo | Inserções (média) | Consultas (média) | Pares |
|---|---|---:|---:|---|
| 16 | uniforme | 16,13 | 15,87 | 0 |
| 128 | uniforme | 126,95 | 129,05 | 0 |
| 1 000 | uniforme | 995,42 | 1 004,58 | 0 |
| 1 000 | vizinhos | 1 008,65 | 991,35 | 486,8 – 491,3 (esperado 500) |
| 1 000 | agrupado σ=50 | 1 008,26 | 991,74 | 49 |
| 10 900 | todos | 10 900 | 10 900 | exato |

Os demais concorrentes dão N exato em todos os casos. Em N = 10 900 a anomalia não apareceu nas execuções de validação, mas havia aparecido em outra execução anterior.

Evidências e o que foi descartado:

- A contagem é dentro dos próprios callbacks, então não é erro de contagem. Os totais por iteração não são inteiros, o que indica casos em que uma entidade foi processada mais de uma vez e outra não.
- ThreadSanitizer sobre o caso (build Debug, `Freyr_Assinc/1000`) não reportou corrida.
- Teste direto: depois do `ExecuteTasks()` da construção, esperei 5 ms e verifiquei se chegavam inserções atrasadas. Nenhuma chegou. Logo, a hipótese de tarefas atrasadas além da barreira não se confirma.

O código do Freyr tem pontos que podem explicar o comportamento (não confirmados como causa):

- `ArchetypeChunk::EnqueueTask` (`include/Freyr/Containers/ArchetypeChunk.hpp:228`) inicia um drenador se `mLocalTaskCounter <= 0`. A verificação e a ação não são atômicas, e o contador de `StartTasks` é incrementado depois de submeter o drenador.
- As tarefas de chunk não são contadas no `TaskCounter` do pool, então `WaitForAllTasks()` não as espera diretamente.
- A fila de chunk tem capacidade `ArchetypeChunkCapacity * 2` e é do tipo MPMC de capacidade fixa.

**Consequência**: os resultados de `Freyr_Assinc` não devem ser usados para comparação até a causa ser identificada ou o caso ser excluído com justificativa. O Freyr síncrono não tem o problema (contagens exatas em todos os casos).

### 3.2 Corrida no Flecs multi (corrigida no uso; alertas internos do flecs 4.2 em aberto)

O uso foi corrigido com dois `progress()` por iteração (ver texto abaixo). Na migração para flecs v4.2.0, o ThreadSanitizer ainda acusa 34 alertas dentro do próprio flecs nesses casos (§0). Não foi verificado se o flecs v4.1.5 tinha os mesmos alertas.


Construção e consulta no mesmo `progress()` se sobrepõem: o Flecs não garante barreira entre dois sistemas multi-thread desse progress. Confirmado com ThreadSanitizer. A correção usa dois `progress()` por iteração, cada um com um sistema ativo. Números anteriores de `ECS_Iteracao_Flecs_Multi` são inválidos.

### 3.3 Consulta ignorava slot após remoção (corrigida)

`Octree::Query` percorria `mElements.size()`, que é a contagem de ocupados, e ignorava o último slot depois de remoções. Corrigido, com teste em `tests/verificacao.cpp`.

## 4. Reprodutibilidade

Comandos de validação (Release):

```bash
CENA_MODO=vizinhos CENA_ARQUETIPOS=2 ./build/ecs_particionamento_espacial \
    --benchmark_filter='/(16|128|1000|10900)(/real_time)?$' --benchmark_min_time=0.05s \
    --benchmark_out=validacao.json --benchmark_out_format=json

python3 tests/validar_espacial.py validacao.json
```

Medição de threads:

```bash
ECS_THREADS=4 CONTAR_THREADS=1 ./build/ecs_particionamento_espacial \
    --benchmark_filter='/10900(/real_time)?$' --benchmark_min_time=0.2s
```

Iterações internas (plano de redução de coleta, valor 1 000 é o padrão):

```bash
ITERACOES=30 ./build/ecs_iteracao_sequencial --benchmark_filter='ECS_Iteracao_Freyr/4000000/4096' --benchmark_repetitions=3
```

Verificação de correção (Release; ThreadSanitizer e AddressSanitizer sem alertas em `verificacao` com v0.44):

```bash
./build/verificacao
```

## 5. Próximos passos

1. Campanha com um processo por caso e rodada (`tests/coleta_isolada.py`), reportando mediana e CV. O isolamento não reduziu a variância no teste da seção 0, mas evita a interferência entre casos, que ainda não foi medida.
2. Medir o custo de marcação de mudança do `Mutation` nos benchmarks de iteração (ex.: comparar com um caminho sem marcação, se a API permitir), e decidir como reportar.
3. Investigar os alertas do ThreadSanitizer no flecs 4.2.0 (`ECS_*_Flecs_Multi`). Decidir se o problema é do flecs ou do uso do benchmark.
4. Ampliar a validação pareada de ITERACOES=100 para cerca de 20 rodadas. Com 10 rodadas, EnTT e Flecs ficaram só levemente fora da margem (ver seção 0).
5. Medição de memória residente e de threads por caso (§2.3).
6. Definir a variante de baixa seletividade (§2.4).
7. Decidir o bloco principal do Freyr antes da coleta (§2.4).
