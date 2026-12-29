-- CodeLabe (Astrolabe) SQLite Schema v1
-- WAL + FTS5 local-first graph cache & knowledge anchor index

CREATE TABLE IF NOT EXISTS projects (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    name               TEXT NOT NULL,
    repo_root_path     TEXT NOT NULL UNIQUE,
    vault_subdir       TEXT,
    stage              TEXT DEFAULT '开发中',
    progress           INTEGER DEFAULT 0,
    color_hex          TEXT DEFAULT '#2563EB',
    last_indexed_oid   TEXT,
    created_at         INTEGER NOT NULL,
    updated_at         INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS source_files (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    rel_path           TEXT NOT NULL,
    language           TEXT,
    file_size          INTEGER DEFAULT 0,
    fs_inode           TEXT,
    content_hash       TEXT,
    git_blob_oid       TEXT,
    commit_churn       INTEGER DEFAULT 0,
    last_modified      INTEGER,
    UNIQUE(project_id, rel_path)
);

CREATE TABLE IF NOT EXISTS symbols (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    file_id            INTEGER NOT NULL REFERENCES source_files(id) ON DELETE CASCADE,
    parent_symbol_id   INTEGER REFERENCES symbols(id) ON DELETE CASCADE,
    qualified_name     TEXT NOT NULL,
    short_name         TEXT NOT NULL,
    kind               TEXT NOT NULL,
    signature          TEXT,
    start_line         INTEGER NOT NULL,
    end_line           INTEGER NOT NULL,
    body_hash          TEXT NOT NULL,
    cluster_id         INTEGER DEFAULT 0,
    in_degree          INTEGER DEFAULT 0,
    out_degree         INTEGER DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_symbols_lookup ON symbols(project_id, qualified_name);
CREATE INDEX IF NOT EXISTS idx_symbols_file   ON symbols(file_id);

CREATE TABLE IF NOT EXISTS symbol_edges (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    src_symbol_id      INTEGER NOT NULL REFERENCES symbols(id) ON DELETE CASCADE,
    dst_symbol_id      INTEGER NOT NULL REFERENCES symbols(id) ON DELETE CASCADE,
    edge_kind          TEXT NOT NULL,
    confidence         TEXT NOT NULL DEFAULT 'EXTRACTED',
    label              TEXT,
    weight             REAL DEFAULT 1.0,
    UNIQUE(project_id, src_symbol_id, dst_symbol_id, edge_kind)
);
CREATE INDEX IF NOT EXISTS idx_edges_src ON symbol_edges(src_symbol_id);
CREATE INDEX IF NOT EXISTS idx_edges_dst ON symbol_edges(dst_symbol_id);

CREATE TABLE IF NOT EXISTS notes (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER REFERENCES projects(id) ON DELETE SET NULL,
    md_rel_path        TEXT NOT NULL UNIQUE,
    title              TEXT NOT NULL,
    tags_json          TEXT DEFAULT '[]',
    updated_at         INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS canvas_nodes (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    board_name         TEXT NOT NULL DEFAULT 'main',
    parent_node_id     INTEGER REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    node_type          TEXT NOT NULL,
    title              TEXT NOT NULL,
    target_file_id     INTEGER REFERENCES source_files(id) ON DELETE SET NULL,
    target_symbol_id   INTEGER REFERENCES symbols(id) ON DELETE SET NULL,
    note_id            INTEGER REFERENCES notes(id) ON DELETE SET NULL,
    asset_rel_path     TEXT,
    sticky_note        TEXT,
    color_hex          TEXT,
    pos_x              REAL DEFAULT 0.0,
    pos_y              REAL DEFAULT 0.0,
    is_pinned          INTEGER DEFAULT 0,
    is_collapsed       INTEGER DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_canvas_board ON canvas_nodes(project_id, board_name);

CREATE TABLE IF NOT EXISTS canvas_links (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    board_name         TEXT NOT NULL DEFAULT 'main',
    src_node_id        INTEGER NOT NULL REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    dst_node_id        INTEGER NOT NULL REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    label              TEXT,
    color_hex          TEXT DEFAULT '#64748B',
    is_dashed          INTEGER DEFAULT 1
);

CREATE TABLE IF NOT EXISTS note_anchors (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    note_id            INTEGER NOT NULL REFERENCES notes(id) ON DELETE CASCADE,
    symbol_id          INTEGER REFERENCES symbols(id) ON DELETE SET NULL,
    file_id            INTEGER REFERENCES source_files(id) ON DELETE SET NULL,
    anchored_qname     TEXT NOT NULL,
    anchored_commit    TEXT NOT NULL,
    anchored_body_hash TEXT NOT NULL,
    is_drifted         INTEGER DEFAULT 0,
    drift_summary      TEXT
);
CREATE INDEX IF NOT EXISTS idx_anchors_drift ON note_anchors(is_drifted);

CREATE VIRTUAL TABLE IF NOT EXISTS search_fts USING fts5(
    entity_type,
    entity_id UNINDEXED,
    project_id UNINDEXED,
    title,
    body,
    tokenize = 'unicode61'
);

CREATE TABLE IF NOT EXISTS tasks (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    parent_task_id     INTEGER REFERENCES tasks(id) ON DELETE CASCADE,
    title              TEXT NOT NULL,
    status             TEXT NOT NULL DEFAULT 'TODO',
    progress           INTEGER DEFAULT 0,
    start_date         TEXT,
    due_date           TEXT,
    git_branch         TEXT,
    git_tag            TEXT,
    sort_order         INTEGER DEFAULT 0
);

CREATE TABLE IF NOT EXISTS task_dependencies (
    predecessor_id     INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    successor_id       INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    dep_type           TEXT DEFAULT 'FS',
    lag_days           INTEGER DEFAULT 0,
    PRIMARY KEY (predecessor_id, successor_id)
);

CREATE TABLE IF NOT EXISTS inbox_items (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    item_type          TEXT NOT NULL,
    title              TEXT,
    content            TEXT,
    asset_rel_path     TEXT,
    suggested_proj_id  INTEGER REFERENCES projects(id) ON DELETE SET NULL,
    is_archived        INTEGER DEFAULT 0,
    created_at         INTEGER NOT NULL
);
