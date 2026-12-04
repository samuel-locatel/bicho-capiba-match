# Decisão de algoritmos — "Meu Pet dos Sonhos"

## Algoritmos escolhidos

1. **KNN** (k-vizinhos mais próximos): ordena os pets mais próximos do perfil desejado.
2. **Distância de Gower**: mede a distância entre usuário e pet misturando campos categóricos, numéricos e booleanos.
3. **Regressão Logística**: aprende, a partir de exemplos, a chance de um pet combinar com o pedido.

Como se encaixam: o sistema primeiro tira quem não pode aparecer (indisponíveis, espécie obrigatória, necessidades especiais recusadas). Gower mede a distância, o KNN fica com os mais próximos, e o score da tela é uma **mistura: 70% Regressão Logística + 30% similaridade de Gower**. A parte da regressão é a probabilidade dividida pelo maior valor visto no treino, para um pedido atendido por completo chegar a 100%. Por isso, no JSON, `score` não é exatamente `0,7·probRL + 0,3·similaridade`.

Os pesos usados pelo Gower foram definidos por nós. Testamos usar os pesos aprendidos pela regressão, mas algumas características (como experiência com animais) quase sumiam do resultado (`PLANO-ML.md`, Desvios 22).

## Por que Regressão Logística e não Naive Bayes ou SVM

Explicação simples, pensando no nosso caso (poucos dados, score na tela, tudo em C++).

| Critério | Regressão Logística | Naive Bayes | SVM |
|---|---|---|---|
| Entrega uma probabilidade para o "92% compatível"? | Sim, direto | Dá números exagerados (quase sempre perto de 0% ou 100%) | Não, precisa de um passo extra de calibração |
| Dá para explicar? | Sim: cada característica tem um peso ("porte pesa mais que cor") | Mais ou menos | Só na versão linear |
| Dificuldade em C++ | Baixa (~60 linhas) | Muito baixa | Alta (otimização complexa, fácil errar) |
| Características que se misturam (porte e espécie andam juntas) | Aguenta bem | Sofre: assume que são independentes, o que é falso aqui | Aguenta bem |
| Poucos dados | Bom, com regularização | Bom | Sensível à configuração |
| Combina com Gower + KNN? | Sim: acrescenta uma probabilidade aprendida | Parcial | Parcial: precisa calibrar antes de misturar com a similaridade |

**Resumo em uma frase:** entre as três, a Regressão Logística é a que entrega uma probabilidade utilizável, deixa ver o peso aprendido de cada característica e é simples de implementar do zero em C++.

**Por que não os outros:**
- **Naive Bayes:** assume que as características não se influenciam. No nosso caso elas se influenciam (um cachorro grande costuma precisar de mais espaço, por exemplo). O resultado também fica extremo, sem meio-termo para mostrar ao usuário.
- **SVM:** é o mais difícil de implementar e o menos explicável. Para virar score, precisa de uma etapa extra, e não traz ganho claro com tão poucos dados.

## Limitações (falar na apresentação)

- O modelo foi treinado com **dados sintéticos**, gerados por uma regra nossa, porque ainda não há histórico de adoções.
- A AUC de 0,91 mostra que a implementação recupera essa regra a partir de rótulos com ruído. **Não** prova que as recomendações agradam adotantes reais.
- O sorteio de treino usa 80% de pets da espécie pedida. Essa proporção é uma suposição, não foi medida em uso real.
- Nem todo peso aprendido faz sentido: o de experiência com animais saiu fraco. Por isso o Gower usa pesos definidos por nós.
- Campo sem informação conta como neutro: um pet com dados faltando pode aparecer bem colocado.
- Pets com informações idênticas para o pedido empatam, e um pedido quase vazio dá 100% para muitos deles.
- Próximo passo: retreinar com curtidas e adoções reais.
