---
stepsCompleted: [1, 2]
inputDocuments: []
session_topic: "Import et construction de la hiérarchie des zones administratives OSM pour réseau routable"
session_goals: "Architecture pipeline: extraction polygones, construction hiérarchie spatiale, association segments"
selected_approach: 'ai-recommended'
techniques_used: ['First Principles Thinking', 'Morphological Analysis', 'Decision Tree Mapping']
ideas_generated: []
context_file: '.bmad/bmm/data/project-context-template.md'
---

# Session de Brainstorming - Import Zones Administratives OSM

**Date:** 2025-12-04
**Participant:** Francois
**Projet:** osm

## Session Overview

**Sujet:** Import et construction de la hiérarchie des zones administratives OSM pour un système de réseau routable

**Objectifs:**
- Extraire les zones administratives OSM (ways fermés + relations multipolygon)
- Construire la hiérarchie spatiale (OSM admin_level 2-11 → système 5 niveaux max)
- Associer les segments routables à la zone administrative la plus fine

### Contexte Technique

- **Stack:** C++, libosmium, GDAL
- **État actuel:** Réseau routable construit avec segments `wayid_originNodeId_destinationNodeId`
- **Contrainte système:** Maximum 5 niveaux hiérarchiques
- **Contrainte OSM:** Hiérarchie parent implicite (déduite spatialement)

### Données requises par zone

| Champ système | Source OSM |
|---------------|------------|
| ID externe | ID du way ou ID de la relation |
| Nom | Tag `name` |
| Niveau | Tag `admin_level` (mapper vers 1-5) |
| Parents | Déduit spatialement via GDAL |

## Technique Selection

**Approche:** AI-Recommended Techniques
**Contexte d'analyse:** Architecture technique complexe - pipeline de données géospatiales

**Techniques recommandées:**

1. **First Principles Thinking:** Déconstruire le problème jusqu'aux vérités fondamentales pour éviter les patterns inadaptés
2. **Morphological Analysis:** Explorer systématiquement toutes les combinaisons de paramètres du pipeline
3. **Decision Tree Mapping:** Mapper les points de décision critiques et identifier les edge cases

**Rationale IA:** Problème de conception d'architecture avec multiples composants interconnectés nécessitant une approche structurée et exhaustive.

---

## Phase 1: First Principles Thinking

### Découverte 1 : Les 6 atomes d'une zone administrative

| # | Propriété | Essence | Implication technique |
|---|-----------|---------|----------------------|
| 1 | **Géométrie** | Morceau délimité de la Terre | Polygone (outer/inner) |
| 2 | **Autorité** | Compétence juridique/org | _Pas dans OSM directement_ |
| 3 | **Identité** | Nom + Type + Code | `name`, `admin_level`, `id` |
| 4 | **Temporalité** | Intervalle de validité | _OSM = snapshot actuel_ |
| 5 | **Hiérarchie** | Place dans un système | Containment spatial |
| 6 | **Uniformité** | Mêmes règles à l'intérieur | _Implicite_ |

### Découverte 2 : Axiome de parenté

> **A est parent direct de B** ⟺
> 1. `geometry(B) ⊆ geometry(A)` _(inclusion totale)_
> 2. `level(A) < level(B)` _(A plus haut dans la hiérarchie)_
> 3. `∄ C : geometry(B) ⊆ geometry(C) ∧ level(A) < level(C) < level(B)` _(pas d'intermédiaire)_

**Formule algorithmique :**
```
parent(B) = argmax { level(A) : A contient B ET level(A) < level(B) }
```

> **Note :** `argmax` = retourne la zone avec le level le plus **élevé** parmi les candidats
> (le plus proche de B dans la hiérarchie). Exemple : pour B level 9, si candidats sont
> level 2, 4, 8 → on prend level 8 (le parent direct).

### Découverte 3 : Stratégies Edge Cases

| Edge Case | Fréquence | Stratégie | Implémentation |
|-----------|-----------|-----------|----------------|
| Micro-dépassements | Très fréquent | Tolérance ε (1%) | `area(B \ A) / area(B) < 0.01` |
| Multi-polygones | Standard | Cas normal | Toujours `MultiPolygon` |
| Inner/outer | Fréquent | Respecter les trous | GDAL gère nativement |
| Chevauchement partiel | Occasionnel | Seuil 95% + QC | Log warning si < 95% |
| Limites identiques | Rare | Pas parent/enfant | Alias/métadonnées |

### Découverte 4 : Mapping Bottom-Up Dynamique

```
Pour chaque segment S:
  1. zones[] = toutes zones où isContainedWithTolerance(S, zone)
  2. Trier zones par admin_level DESC (fin → grossier)
  3. Dédupliquer par level (garder 1 zone par level)
  4. Prendre les min(5, zones.length) premiers
  5. Mapper niveau_système[5] = plus fin, niveau_système[1] = plus grossier
```

---

## Phase 2: Morphological Analysis

### Matrice des décisions

| # | Paramètre | Décision | Justification |
|---|-----------|----------|---------------|
| **P1** | Source OSM | Ways + Relations (priorité relation) | Couverture complète |
| **P2** | Construction polygone | Hybride: libosmium → GDAL | Best of both |
| **P3** | Stockage géométrie | OGRGeometry* (mémoire) → X/Y export | Performance + compatibilité BD |
| **P4** | Index spatial | R-Tree GDAL | Expérience existante |
| **P5** | Test containment | PreparedGeometry + fallback tolérance 1% | Performance + edge cases |
| **P6** | Construction hiérarchie | Batch par level (fin → grossier) | O(N log N), aligné OSM |
| **P7** | Association segment | Point milieu + fallback % overlap | Un segment = une zone |

### Architecture retenue

```
┌─────────────────────────────────────────────────────────────┐
│  libosmium (parsing)                                        │
│  ├── osmium::area::Assembler (RECOMMANDÉ)                  │
│  │   → Assemblage automatique multipolygons                │
│  │   → Gestion outer/inner native                          │
│  │   → Validation topologie intégrée                       │
│  └── Alternative: RelationManager + assemblage manuel      │
└─────────────────────┬───────────────────────────────────────┘
                      ▼
┌─────────────────────────────────────────────────────────────┐
│  GDAL/OGR (géométrie + spatial)                            │
│  ├── OGRGeometry* en mémoire                               │
│  ├── R-Tree index spatial                                  │
│  ├── PreparedGeometry pour containment rapide              │
│  └── Fallback tolérance 1% si échec strict                 │
└─────────────────────┬───────────────────────────────────────┘
                      ▼
┌─────────────────────────────────────────────────────────────┐
│  Construction hiérarchie                                    │
│  ├── Batch par admin_level (10→9→8→...→2)                  │
│  ├── Parent = plus petit contenant de level supérieur      │
│  └── Mapping bottom-up: 5 niveaux max                      │
└─────────────────────┬───────────────────────────────────────┘
                      ▼
┌─────────────────────────────────────────────────────────────┐
│  Association segments → zones                               │
│  ├── Point milieu du segment                               │
│  ├── Fallback % overlap si frontière                       │
│  └── Un segment = une zone (la plus fine)                  │
└─────────────────────┬───────────────────────────────────────┘
                      ▼
┌─────────────────────────────────────────────────────────────┐
│  Export BD                                                  │
│  ├── Court terme: extraction X/Y par point                 │
│  └── Long terme: colonnes geometry SGBD                    │
└─────────────────────────────────────────────────────────────┘
```

---

## Phase 3: Decision Tree Mapping

### Étape 1 : Extraction OSM

```
Élément OSM
├─ RELATION avec type=boundary|multipolygon ?
│   ├─ boundary=administrative OU admin_level existe ?
│   │   ├─ admin_level ∈ [2-11] ?
│   │   │   └─ ✅ VALIDE → osmium::area::Assembler
│   │   └─ ❌ IGNORER
│   └─ ❌ IGNORER
└─ WAY fermé avec boundary=administrative + admin_level ?
    ├─ Pas dans une relation déjà traitée ?
    │   └─ ✅ VALIDE → osmium::area::Assembler
    └─ ❌ IGNORER (doublon)
```

**Règles clés :**
- Accepter `type=boundary` OU `type=multipolygon`
- Si `boundary` manquant mais `admin_level` présent → accepter + QC warning
- Utiliser `osmium::area::Assembler` pour assemblage automatique multipolygons
- L'Assembler gère automatiquement outer/inner et ignore les rôles non pertinents

### Étape 2 : Construction géométrie

```
Zone extraite
├─ Relation → Assembler ways outer/inner
│   ├─ Gap ≤ 0.5m → connecter
│   ├─ Gap > 0.5m → ❌ échec assemblage
│   └─ Inner invalide → ignorer inner, garder outer
├─ Way fermé → OGRPolygon direct
└─ Validation:
    ├─ IsValid() ? → sinon MakeValid()
    ├─ Aire < 100m² → ❌ rejet
    ├─ Aire < 50,000m² → ⚠️ QC warning
    └─ ✅ Géométrie valide
```

**Seuils :**
- Gap tolerance: 0.5m
- Aire rejet: < 100 m²
- Aire warning: < 50,000 m²

### Étape 3 : Construction hiérarchie

```
Pour chaque level (10→9→8→...→2):
  Pour chaque zone Z de ce level:
    ├─ Query R-Tree: candidates avec level < Z.level
    ├─ Test containment (PreparedGeometry + tolérance 1%)
    ├─ Parent = candidate avec level le plus élevé
    └─ Pas de parent trouvé ?
        ├─ Level 2 → ✅ Racine normale
        └─ Level > 2 → ⚠️ Orphelin (racine indépendante + QC)
```

**Principe :** Ne jamais inventer de parent. Hiérarchie incomplète > hiérarchie fausse.

### Étape 4 : Association segments → zones

```
Pour chaque segment S:
  ├─ midpoint = point à 50% de la longueur
  ├─ Query R-Tree avec midpoint
  ├─ Filtrer zones qui contiennent midpoint
  ├─ Aucune zone ?
  │   ├─ Fallback 1: buffer 10m autour midpoint
  │   └─ Fallback 2: % overlap avec ligne complète
  ├─ Plusieurs zones → prendre level le plus élevé (plus fine)
  └─ Récupérer hiérarchie (max 5 niveaux, bottom-up)
```

---

## Synthèse finale

### Vue d'ensemble du pipeline

```
┌──────────────────────────────────────────────────────────────────────────┐
│                    PIPELINE IMPORT ZONES ADMINISTRATIVES OSM             │
│                              Architecture v1                              │
└──────────────────────────────────────────────────────────────────────────┘

     OSM PBF/XML
          │
          ▼
┌─────────────────────┐
│  1. EXTRACTION      │  libosmium: RelationManager + not_in_any_relation
│     Relations +     │  Filtres: type=boundary|multipolygon
│     Ways orphelins  │           boundary=administrative, admin_level 2-11
└─────────┬───────────┘
          ▼
┌─────────────────────┐
│  2. GÉOMÉTRIE       │  GDAL/OGR: Assemblage ways → OGRMultiPolygon
│     Assemblage +    │  Validation: IsValid(), MakeValid()
│     Validation      │  Seuils: gap 0.5m, aire min 100m²
└─────────┬───────────┘
          ▼
┌─────────────────────┐
│  3. HIÉRARCHIE      │  R-Tree + PreparedGeometry
│     Parent/enfant   │  Batch par level (10→2)
│     Bottom-up       │  Tolérance 1%, orphelins acceptés
└─────────┬───────────┘
          ▼
┌─────────────────────┐
│  4. ASSOCIATION     │  Point milieu segment
│     Segments →      │  Fallback: buffer 10m, % overlap
│     Zones           │  Max 5 niveaux par segment
└─────────┬───────────┘
          ▼
┌─────────────────────┐
│  5. EXPORT BD       │  Court terme: X/Y extraction
│                     │  Long terme: colonnes geometry
└─────────────────────┘
```

### Décisions clés documentées

| Décision | Choix | Justification |
|----------|-------|---------------|
| Source OSM | Ways + Relations | Couverture complète |
| Parsing | libosmium avec area::Assembler | Assemblage auto + validation |
| Géométrie | OGRGeometry* | Opérations spatiales natives |
| Index | R-Tree GDAL | Expérience existante |
| Containment | PreparedGeometry + fallback 1% | Performance + edge cases |
| Hiérarchie | Batch par level | O(N log N), aligné OSM |
| Orphelins | Racines indépendantes | Ne jamais inventer de parent |
| Association | Point milieu | Un segment = une zone |
| Mapping levels | Bottom-up dynamique | Adaptatif multi-pays |

### Seuils de production

| Paramètre | Valeur | Type |
|-----------|--------|------|
| Gap assemblage | 0.5 m | Hard |
| Aire rejet | < 100 m² | Hard |
| Aire warning | < 50,000 m² | Soft |
| Tolérance containment | 1% | Soft |
| Buffer fallback | 10 m | Soft |
| Niveaux max | 5 | Hard (système) |

### Principes fondamentaux établis

1. **Axiome de parenté :** A parent de B ⟺ plus petit contenant + level supérieur (argmax)
2. **Intégrité :** Ne jamais inventer de relation hiérarchique
3. **Robustesse :** Tolérance pour micro-dépassements, rejet pour erreurs graves
4. **Traçabilité :** QC logging pour toutes les anomalies

### Glossaire

| Terme | Signification |
|-------|---------------|
| **QC** | Quality Control - logs d'anomalies, warnings et erreurs pour révision |
| **argmax** | Argument du maximum - retourne l'élément qui maximise une fonction |
| **PreparedGeometry** | Géométrie pré-calculée GDAL/GEOS pour tests spatiaux rapides |
| **Orphelin** | Zone admin sans parent trouvé (acceptée comme racine indépendante) |

### Prochaines étapes suggérées

1. [ ] Implémenter extraction libosmium (relations + ways)
2. [ ] Implémenter assemblage GDAL avec validation
3. [ ] Implémenter construction hiérarchie avec R-Tree
4. [ ] Implémenter association segments
5. [ ] Tests unitaires sur données OSM réelles
6. [ ] Benchmark performance sur région complète

---

*Session de brainstorming facilitée par Mary, Business Analyst*
*Techniques utilisées: First Principles Thinking, Morphological Analysis, Decision Tree Mapping*

