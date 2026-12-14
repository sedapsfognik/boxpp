# Applies one database's migrations (db/<resource>/migrations) with dbmate, as
# a Kubernetes Job, once per change of the migration files, before the
# service's pods roll out. The apply waits for the Job and fails when it fails
# (`kubectl -n <namespace> logs job/<name> --all-containers` shows why).
#
# During a rolling update the old pods keep running on the new schema, so a
# migration must stay compatible with the release before it: expand, then
# contract (add a column now, drop the old one a release later).
#
# The Job runs three steps, each idempotent:
#   1. access  (admin)  the owner user may create in `public`
#   2. dbmate  (owner)  the migrations; the owner owns what they create
#   3. grants  (owner)  the service's user may read and write every table's rows
#                       and use its sequences, never change the schema

terraform {
  required_providers {
    kubernetes = { source = "hashicorp/kubernetes" }
  }
}

variable "name" {
  description = "The database's resource name, e.g. ledger"
  type        = string
}

variable "prefix" {
  type = string
}

variable "namespace" {
  type = string
}

variable "migrations_dir" {
  description = "The database's migrations folder"
  type        = string
}

variable "url" {
  description = "dbmate URL: the owner user, straight to the database"
  type        = string
  sensitive   = true
}

variable "admin_url" {
  description = "A URL, on the database, of a user that may grant CREATE on `public` (its owner)"
  type        = string
  sensitive   = true
}

variable "owner" {
  description = "The user that runs the migrations"
  type        = string
}

variable "user" {
  description = "The service's user, granted rows only"
  type        = string
}

locals {
  images = jsondecode(file("${path.module}/../../../images.json"))
  files  = sort(fileset(var.migrations_dir, "*.sql"))
  hash   = substr(sha1(join(",", [for f in local.files : "${f}:${filesha1("${var.migrations_dir}/${f}")}"])), 0, 10)
  full   = "${var.prefix}-migrate-${var.name}-${local.hash}"

  access_sql = "GRANT USAGE, CREATE ON SCHEMA public TO \"${var.owner}\"; GRANT USAGE ON SCHEMA public TO \"${var.user}\";"
  grants_sql = join(" ", [
    "GRANT SELECT, INSERT, UPDATE, DELETE ON ALL TABLES IN SCHEMA public TO \"${var.user}\";",
    "GRANT USAGE, SELECT ON ALL SEQUENCES IN SCHEMA public TO \"${var.user}\";",
  ])
}

# Migration names (<timestamp>_<words>.sql) are valid ConfigMap keys.
resource "kubernetes_config_map_v1" "migrations" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }
  data = { for f in local.files : f => file("${var.migrations_dir}/${f}") }
}

resource "kubernetes_secret_v1" "urls" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }
  data = {
    DATABASE_URL = var.url
    ADMIN_URL    = var.admin_url
  }
}

resource "kubernetes_job_v1" "this" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }

  spec {
    backoff_limit = 2

    template {
      metadata {
        labels = { app = "${var.prefix}-migrate-${var.name}" }
      }

      spec {
        restart_policy = "Never"

        init_container {
          name    = "access"
          image   = local.images.postgres
          command = ["sh", "-c", "psql \"$ADMIN_URL\" -v ON_ERROR_STOP=1 -c '${local.access_sql}'"]
          env_from {
            secret_ref {
              name = kubernetes_secret_v1.urls.metadata[0].name
            }
          }
        }

        init_container {
          name  = "dbmate"
          image = local.images.dbmate
          args  = ["--migrations-dir", "/migrations", "--no-dump-schema", "--wait", "--wait-timeout", "120s", "up"]
          env_from {
            secret_ref {
              name = kubernetes_secret_v1.urls.metadata[0].name
            }
          }
          volume_mount {
            name       = "migrations"
            mount_path = "/migrations"
            read_only  = true
          }
        }

        container {
          name    = "grants"
          image   = local.images.postgres
          command = ["sh", "-c", "psql \"$DATABASE_URL\" -v ON_ERROR_STOP=1 -c '${local.grants_sql}'"]
          env_from {
            secret_ref {
              name = kubernetes_secret_v1.urls.metadata[0].name
            }
          }
        }

        volume {
          name = "migrations"
          config_map {
            name = kubernetes_config_map_v1.migrations.metadata[0].name
          }
        }
      }
    }
  }

  wait_for_completion = true

  timeouts {
    create = "10m"
    update = "10m"
  }
}

output "applied" {
  description = "Changes when the Job ran: the service's Deployment waits on it"
  value       = kubernetes_job_v1.this.metadata[0].name
}
