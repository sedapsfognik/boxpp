# Another stack's outputs, read from its state in the Spaces bucket where every stack keeps it
# (boxpp-terraform, <environment>/<owner>/<stack>.tfstate; the stacks' `backend "s3"` blocks). The
# bucket's key comes from the environment: AWS_ACCESS_KEY_ID and AWS_SECRET_ACCESS_KEY
# (tools/boxpp-terraform passes them through).
#
#   module "environment" {
#     source = "…/service/infra/modules/digitalocean/stack-state"
#     key    = "${var.environment}/environment/cloud.tfstate"
#   }
#   locals { environment = module.environment.outputs }

variable "key" {
  description = "The stack's state in the bucket: <environment>/<owner>/<stack>.tfstate"
  type        = string
}

variable "bucket" {
  type    = string
  default = "boxpp-terraform"
}

variable "region" {
  type    = string
  default = "fra1"
}

data "terraform_remote_state" "this" {
  backend = "s3"
  config = {
    bucket                      = var.bucket
    key                         = var.key
    region                      = var.region
    endpoints                   = { s3 = "https://${var.region}.digitaloceanspaces.com" }
    skip_credentials_validation = true
    skip_requesting_account_id  = true
    skip_metadata_api_check     = true
    skip_region_validation      = true
    skip_s3_checksum            = true
  }
}

output "outputs" {
  description = "The stack's outputs"
  value       = data.terraform_remote_state.this.outputs
}
