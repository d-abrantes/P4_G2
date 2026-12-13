#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAXSENSORES 10
#define MAXLEITURAS 20

typedef struct
{
    char  id[32];
    float ganho;
    float desvio;
    float tmin;
    float tmax;
} ficha;

ficha sensores[MAXSENSORES];       // sensores.csv
int   nsensores = 0;

typedef struct
{
    int   sensor;                 
    int   instante;
    int   valor;
    float temp;
} dados;

typedef struct
{
    int   ntotal;
    float media;
    float min;
    int   tofmin;                  // -1 = nada lido
    float max;
    int   tofmax;
    float desvio;
} estatistica;

enum { L_OK, L_FIM, L_VAZIA, L_DESCONHECIDO, L_INVALIDA };

/* ---------- sensors ---------- */

float converter(const ficha *s, int valor)
{
    return s->ganho * valor / 1023.0f + s->desvio;
}

int verificartemp(const ficha *s, float x)
{
    return (s->tmin <= x && x <= s->tmax);
}

int cmpsensor(const char *id)              // index, ou -1 nada
{
    for (int i = 0; i < nsensores; i++)
    {
        if (strcmp(id, sensores[i].id) == 0)
            return i;
    }
    return -1;
}

/* ---------- analisar varias coisas---------- */

int e_inteiro(const char *s, int *out)
{
    return s != NULL && sscanf(s, "%d", out) == 1;
}

int analisarlinha(char *linha, const char *delim, dados *d)
{
    char *id = strtok(linha, delim);
    if (id == NULL)                 return L_VAZIA;
    if (strcmp(id, "FIM") == 0)     return L_FIM;

    int indice = cmpsensor(id);                 
    if (indice < 0)                 return L_DESCONHECIDO;

    char *pinstante = strtok(NULL, delim);
    char *pvalor    = strtok(NULL, delim);
    int instante, valor;

    if (!e_inteiro(pinstante, &instante) || instante < 0 || !e_inteiro(pvalor, &valor) || valor < 0 || valor > 1023)
        return L_INVALIDA;

    d->sensor   = indice;
    d->instante = instante;
    d->valor    = valor;
    return L_OK;
}

int cmpinstante(int indicesensor, dados *dado, int n, int instante)
{
    for (int a = 0; a < n; a++)
    {
        if (dado[a].sensor == indicesensor && dado[a].instante == instante)
            return 1;
    }
    return 0;
}

//statistics 

int somantotal(estatistica *stat)
{
    int nall = 0;
    for (int a = 0; a < nsensores; a++)
        nall += stat[a].ntotal;
    return nall;
}

void minimo(estatistica *stat, dados *dado, int nall)
{
    for (int a = 0; a < nsensores; a++)
        for (int i = 0; i < nall; i++)
            if (dado[i].sensor == a
                && (stat[a].tofmin == -1 || dado[i].temp < stat[a].min))
            {
                stat[a].min    = dado[i].temp;
                stat[a].tofmin = dado[i].instante;
            }
}

void maximo(estatistica *stat, dados *dado, int nall)
{
    for (int a = 0; a < nsensores; a++)
        for (int i = 0; i < nall; i++)
            if (dado[i].sensor == a
                && (stat[a].tofmax == -1 || dado[i].temp > stat[a].max))
            {
                stat[a].max    = dado[i].temp;
                stat[a].tofmax = dado[i].instante;
            }
}

void calmedia(estatistica *stat, dados *dado, int nall)
{
    for (int a = 0; a < nsensores; a++)
    {
        float soma = 0;
        for (int i = 0; i < nall; i++)
            if (dado[i].sensor == a)
                soma += dado[i].temp;
        if (stat[a].ntotal > 0)
            stat[a].media = soma / stat[a].ntotal;
    }
}

void caldesvio(estatistica *stat, dados *dado, int nall)
{
    for (int a = 0; a < nsensores; a++)
    {
        float somadist = 0;
        for (int i = 0; i < nall; i++)
            if (dado[i].sensor == a)
                somadist += pow(dado[i].temp - stat[a].media, 2);
        if (stat[a].ntotal > 0)
            stat[a].desvio = sqrt(somadist / stat[a].ntotal);
    }
}

void resultados(estatistica *stat, dados *dado, int nall)
{
    printf("\nLeituras registadas (sensor instante: valor -> temperatura):\n");
    for (int i = 0; i < nall; i++)
        printf("%s %d: %3d -> %6.2f\n", sensores[dado[i].sensor].id,
               dado[i].instante, dado[i].valor, dado[i].temp);

    for (int a = 0; a < nsensores; a++)
    {
        if (stat[a].ntotal > 0)
        {
            printf("\nSensor %s\n", sensores[a].id);
            printf("Número de valores lidos: %d\n", stat[a].ntotal);
            printf("Temperatura mínima:%10.2f\n", stat[a].min);
            printf("Temperatura máxima:%10.2f\n", stat[a].max);
            printf("Temperatura média:%11.2f\n",  stat[a].media);
            printf("Desvio-padrão:%15.2f\n",      stat[a].desvio);
        }
    }
}

/* ---------- ficheiro ---------- */

int carregarsensores(const char *nomeficheiro)       // 1 = ok, 0 = termina
{
    FILE *f = fopen(nomeficheiro, "r");
    if (f == NULL)
    {
        fprintf(stderr, "Aviso: não foi possível abrir %s\n", nomeficheiro);
        return 0;
    }

    char linha[256];
    if (fgets(linha, sizeof linha, f) == NULL)
    {
        fprintf(stderr, "Aviso: %s não tem dados\n", nomeficheiro);
        fclose(f);
        return 0;
    }
    linha[strcspn(linha, "\r\n")] = '\0';
    if (strcmp(linha, "Nome,ganho,desvio,tMin,tMax") != 0)
    {
        fprintf(stderr, "Erro: cabeçalho de %s incorreto\n", nomeficheiro);
        fclose(f);
        return 0;
    }

    int nlinha = 1;
    while (nsensores < MAXSENSORES && fgets(linha, sizeof linha, f) != NULL)
    {
        nlinha++;
        linha[strcspn(linha, "\r\n")] = '\0';
        if (linha[0] == '\0')
            continue;

        ficha s;
        int n = 0;
        if (sscanf(linha, "%31[^,],%f,%f,%f,%f%n",s.id, &s.ganho, &s.desvio, &s.tmin, &s.tmax, &n) == 5 && linha[n] == '\0')
            sensores[nsensores++] = s;
        else
            fprintf(stderr, "Aviso: linha %d de %s mal formatada, descartada\n",nlinha, nomeficheiro);
    }
    fclose(f);

    if (nsensores == 0)
    {
        fprintf(stderr, "Aviso: %s não tem dados\n", nomeficheiro);
        return 0;
    }
    return 1;
}

FILE *abrirdados(int argc, char *argv[])
{
    if (argc > 1)                                  
    {
        FILE *f = fopen(argv[1], "r");
        if (f != NULL)
            return f;
    }
    
    // n encontrou o nome, vai pedilo...
    char nome[200];
    while (1)                  
    {
        printf("Nome do ficheiro de dados: ");
        if (fgets(nome, sizeof nome, stdin) == NULL)
            return NULL;
        nome[strcspn(nome, "\r\n")] = '\0';

        FILE *f = fopen(nome, "r");
        if (f != NULL)
            return f;
        printf("Ficheiro não encontrado\n");
    }
}


int main(int argc, char *argv[])
{
    if (!carregarsensores("sensores.csv"))
        return 1;

    FILE *f = abrirdados(argc, argv);
    if (f == NULL)
        return 1;

    char linha[256];
    if (fgets(linha, sizeof linha, f) == NULL
        || (linha[strcspn(linha, "\r\n")] = '\0', strcmp(linha, "sensor,instante,valor") != 0))
    {
        fprintf(stderr, "Erro: cabeçalho do ficheiro de dados incorreto\n");
        fclose(f);
        return 1;
    }

    estatistica stat[MAXSENSORES];
    for (int a = 0; a < nsensores; a++)
    {
        stat[a].ntotal = 0;
        stat[a].tofmin = -1;
        stat[a].tofmax = -1;
    }

    dados dado[MAXLEITURAS];
    int n = 0;            // apenas validas
    int contagem = 0;     // tudo

    while (contagem < MAXLEITURAS && fgets(linha, sizeof linha, f) != NULL)
    {
        dados d;
        int r = analisarlinha(linha, ",\r\n", &d);

        if (r == L_FIM)   break;
        if (r == L_VAZIA) continue;
        if (r == L_DESCONHECIDO) { printf("Sensor desconhecido\n"); continue; }
        if (r == L_INVALIDA)     { printf("Linha inválida\n");      continue; }

        if (cmpinstante(d.sensor, dado, n, d.instante))
            continue;                                // duplicados

        contagem++;                                  // valid or out of range
        float temp = converter(&sensores[d.sensor], d.valor);

        if (!verificartemp(&sensores[d.sensor], temp))
        {
            printf("Valor fora da gama\n");
            continue;
        }

        printf("[%s]: %.2f (t=%d)\n", sensores[d.sensor].id, temp, d.instante);
        d.temp = temp;
        dado[n++] = d;
        stat[d.sensor].ntotal++;
    }
    fclose(f);

    int nall = somantotal(stat);
    if (nall == 0)
    {
        printf("Nenhum valor válido lido\n");
        return 0;
    }

    minimo(stat, dado, nall);
    maximo(stat, dado, nall);
    calmedia(stat, dado, nall);
    caldesvio(stat, dado, nall);
    resultados(stat, dado, nall);

    return 0;
}
