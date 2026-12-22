#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct
{
    char  id[32];
    float ganho;
    float desvio;
    float tmin;
    float tmax;
} ficha;

ficha *sensores = NULL;            // [v9-1] dynamic array, filled from sensores.csv
int    nsensores = 0;

typedef struct
{
    int   sensor;
    int   instante;
    int   valor;
    float temp;
} dados;

typedef struct
{
    int    ntotal;
    double media;                
    float  min;
    int    tofmin;                 // -1 = nothing read
    float  max;
    int    tofmax;
    double desvio;
} estatistica;

#define VAZIO (~0ULL)              // marks an empty slot in the hash table

typedef struct                     // [v9-2] everything about the readings
{
    dados *dado;                   // readings stored
    int    n;                      // how many are stored
    int    cap;                    // how many fit before growing
    unsigned long long *tab;       // set of (sensor, instante) already used
    size_t tabcap;                 // slots in the table (power of 2)
    size_t tabn;                   // slots in use
} registo;

enum { L_OK, L_FIM, L_VAZIA, L_DESCONHECIDO, L_INVALIDA };
enum { LER_OK, LER_CABECALHO, LER_MEMORIA };

/* ---------- sensors ---------- */

float converter(const ficha *s, int valor)
{
    return s->ganho * valor / 1023.0f + s->desvio;
}

int verificartemp(const ficha *s, float x)
{
    return (s->tmin <= x && x <= s->tmax);
}

int cmpsensor(const char *id)              // index, or -1
{
    for (int i = 0; i < nsensores; i++)
    {
        if (strcmp(id, sensores[i].id) == 0)
            return i;
    }
    return -1;
}

/* ---------- analysing a line ---------- */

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

/* ---------- duplicates: hash table ---------- */

unsigned long long chave(int sensor, int instante)
{
    return ((unsigned long long)sensor << 32) | (unsigned int)instante;
}

size_t hashchave(unsigned long long k)
{
    k *= 0x9E3779B97F4A7C15ULL;
    return (size_t)(k >> 32);
}

int tab_existe(const registo *r, unsigned long long k)      // 1 = already used
{
    if (r->tabcap == 0)
        return 0;
    size_t i = hashchave(k) & (r->tabcap - 1);
    while (r->tab[i] != VAZIO)
    {
        if (r->tab[i] == k)
            return 1;
        i = (i + 1) & (r->tabcap - 1);
    }
    return 0;
}

void tab_colocar(unsigned long long *tab, size_t cap, unsigned long long k)
{
    size_t i = hashchave(k) & (cap - 1);
    while (tab[i] != VAZIO)
        i = (i + 1) & (cap - 1);
    tab[i] = k;
}

int tab_inserir(registo *r, unsigned long long k)           // 1 = ok, 0 = no memory
{
    if ((r->tabn + 1) * 2 > r->tabcap)                       // more than half full: grow
    {
        size_t novacap = r->tabcap ? r->tabcap * 2 : 64;
        unsigned long long *nova = malloc(novacap * sizeof *nova);
        if (nova == NULL)
            return 0;
        memset(nova, 0xFF, novacap * sizeof *nova);          // every slot empty
        for (size_t i = 0; i < r->tabcap; i++)
            if (r->tab[i] != VAZIO)
                tab_colocar(nova, novacap, r->tab[i]);
        free(r->tab);
        r->tab    = nova;
        r->tabcap = novacap;
    }
    tab_colocar(r->tab, r->tabcap, k);
    r->tabn++;
    return 1;
}

/* ---------- storing a reading ---------- */

int registo_adicionar(registo *r, const dados *d)           // 1 = ok, 0 = no memory
{
    if (r->n == r->cap)
    {
        int novacap = r->cap ? r->cap * 2 : 16;
        dados *novo = realloc(r->dado, (size_t)novacap * sizeof *novo);
        if (novo == NULL)
            return 0;                                        // r->dado is still valid
        r->dado = novo;
        r->cap  = novacap;
    }
    if (!tab_inserir(r, chave(d->sensor, d->instante)))
        return 0;
    r->dado[r->n++] = *d;
    return 1;
}

/* ---------- statistics (one pass over the readings) ---------- */

void contar(estatistica *stat, dados *dado, int nall)
{
    for (int i = 0; i < nall; i++)
        stat[dado[i].sensor].ntotal++;
}

void minimo(estatistica *stat, dados *dado, int nall)
{
    for (int i = 0; i < nall; i++)
    {
        estatistica *s = &stat[dado[i].sensor];
        if (s->tofmin == -1 || dado[i].temp < s->min)
        {
            s->min    = dado[i].temp;
            s->tofmin = dado[i].instante;
        }
    }
}

void maximo(estatistica *stat, dados *dado, int nall)
{
    for (int i = 0; i < nall; i++)
    {
        estatistica *s = &stat[dado[i].sensor];
        if (s->tofmax == -1 || dado[i].temp > s->max)
        {
            s->max    = dado[i].temp;
            s->tofmax = dado[i].instante;
        }
    }
}

void calmedia(estatistica *stat, dados *dado, int nall)
{
    for (int i = 0; i < nall; i++)
        stat[dado[i].sensor].media += dado[i].temp;          // sum
    for (int a = 0; a < nsensores; a++)
        if (stat[a].ntotal > 0)
            stat[a].media /= stat[a].ntotal;                 // sum -> mean
}

void caldesvio(estatistica *stat, dados *dado, int nall)
{
    for (int i = 0; i < nall; i++)
    {
        estatistica *s = &stat[dado[i].sensor];
        double dif = dado[i].temp - s->media;
        s->desvio += dif * dif;
    }
    for (int a = 0; a < nsensores; a++)
        if (stat[a].ntotal > 0)
            stat[a].desvio = sqrt(stat[a].desvio / stat[a].ntotal);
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

/* ---------- files ---------- */

int carregarsensores(const char *nomeficheiro)       // 1 = ok, 0 = terminate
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
    int capsens = 0;                                  // [v9-1] space reserved so far
    while (fgets(linha, sizeof linha, f) != NULL)     // [v9-1] no limit of 10
    {
        nlinha++;
        linha[strcspn(linha, "\r\n")] = '\0';
        if (linha[0] == '\0')
            continue;

        ficha s;
        int n = 0;
        if (sscanf(linha, "%31[^,],%f,%f,%f,%f%n", s.id, &s.ganho, &s.desvio, &s.tmin, &s.tmax, &n) == 5 && linha[n] == '\0')
        {
            if (nsensores == capsens)                 // [v9-1] full: make room
            {
                int novacap = capsens ? capsens * 2 : 8;
                ficha *novo = realloc(sensores, (size_t)novacap * sizeof *novo);
                if (novo == NULL)
                {
                    fprintf(stderr, "Aviso: sem memória para ler os sensores de %s\n", nomeficheiro);
                    fclose(f);
                    return 0;
                }
                sensores = novo;
                capsens  = novacap;
            }
            sensores[nsensores++] = s;
        }
        else
            fprintf(stderr, "Aviso: linha %d de %s mal formatada, descartada\n", nlinha, nomeficheiro);
    }
    fclose(f);

    if (nsensores == 0)
    {
        fprintf(stderr, "Aviso: %s não tem dados\n", nomeficheiro);
        return 0;
    }
    return 1;
}

int lerdados(FILE *f, registo *r)                    // reads ONE file, once
{
    char linha[256];
    if (fgets(linha, sizeof linha, f) == NULL
        || (linha[strcspn(linha, "\r\n")] = '\0', strcmp(linha, "sensor,instante,valor") != 0))
        return LER_CABECALHO;

    while (fgets(linha, sizeof linha, f) != NULL)    // [v9-2] no limit of readings
    {
        dados d;
        int res = analisarlinha(linha, ",\r\n", &d);

        if (res == L_FIM)   break;                   // [v9-3] ends only this file
        if (res == L_VAZIA) continue;
        if (res == L_DESCONHECIDO) { printf("Sensor desconhecido\n"); continue; }
        if (res == L_INVALIDA)     { printf("Linha inválida\n");      continue; }

        if (tab_existe(r, chave(d.sensor, d.instante)))
            continue;                                // duplicate

        float temp = converter(&sensores[d.sensor], d.valor);
        if (!verificartemp(&sensores[d.sensor], temp))
        {
            printf("Valor fora da gama\n");
            continue;
        }

        d.temp = temp;
        if (!registo_adicionar(r, &d))
        {
            fprintf(stderr, "Aviso: sem memória, leitura do ficheiro terminada\n");
            return LER_MEMORIA;
        }
        printf("[%s]: %.2f (t=%d)\n", sensores[d.sensor].id, temp, d.instante);
    }
    return LER_OK;
}

FILE *pedirficheiro(void)
{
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

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    registo reg = {0};                               // everything at 0 / NULL
    estatistica *stat = NULL;
    int codigo = 0;

    if (!carregarsensores("sensores.csv"))
    {
        free(sensores);                              // may be partly filled
        return 1;
    }

    stat = calloc(nsensores, sizeof *stat);          // [v9-1] one per sensor, zeroed
    if (stat == NULL)
    {
        fprintf(stderr, "Aviso: sem memória para as estatísticas\n");
        free(sensores);
        return 1;
    }
    for (int a = 0; a < nsensores; a++)
    {
        stat[a].tofmin = -1;
        stat[a].tofmax = -1;
    }

    int existentes = 0;                              // [v9-3] files that exist
    int semmemoria = 0;

    for (int k = 1; k < argc && !semmemoria; k++)    // [v9-3] every file given
    {
        FILE *f = fopen(argv[k], "r");
        if (f == NULL)
        {
            fprintf(stderr, "Aviso: ficheiro %s não encontrado, ignorado\n", argv[k]);
            continue;
        }
        existentes++;
        int r = lerdados(f, &reg);
        fclose(f);

        if (r == LER_CABECALHO)
            fprintf(stderr, "Aviso: cabeçalho de %s incorreto, ficheiro ignorado\n", argv[k]);
        else if (r == LER_MEMORIA)
            semmemoria = 1;
    }

    if (existentes == 0)                             // none given or none exists: ask
    {
        FILE *f = pedirficheiro();
        if (f == NULL)
            codigo = 1;
        else
        {
            int r = lerdados(f, &reg);
            fclose(f);
            if (r == LER_CABECALHO)
            {
                fprintf(stderr, "Erro: cabeçalho do ficheiro de dados incorreto\n");
                codigo = 1;
            }
        }
    }

    if (codigo == 0)
    {
        if (reg.n == 0)
            printf("Nenhum valor válido lido\n");
        else
        {
            contar(stat, reg.dado, reg.n);
            minimo(stat, reg.dado, reg.n);
            maximo(stat, reg.dado, reg.n);
            calmedia(stat, reg.dado, reg.n);
            caldesvio(stat, reg.dado, reg.n);
            resultados(stat, reg.dado, reg.n);
        }
    }

    free(stat);                                      // release everything
    free(reg.dado);
    free(reg.tab);
    free(sensores);
    return codigo;
}
