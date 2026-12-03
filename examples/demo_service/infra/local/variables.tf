variable "service_image" {
  description = "The demo_service image, built with examples/demo_service/docker/Dockerfile.builder"
  type        = string
  default     = "demo-service:latest"
}

variable "telegram_bot_token" {
  description = "Token of the `main` Telegram bot (resources.tgbot). The service does not start without it. Pass it as TF_VAR_telegram_bot_token."
  type        = string
  default     = ""
  sensitive   = true
}

variable "public_api_key" {
  description = "API key of the `public` HTTP server"
  type        = string
  default     = "public-api-key-change-in-production"
  sensitive   = true
}

variable "admin_api_key" {
  description = "API key of the `admin` HTTP server (echo, notes)"
  type        = string
  default     = "secret-api-key-change-in-production"
  sensitive   = true
}

variable "ports" {
  description = "Ports of the service's own servers, published on this machine"
  type = object({
    http_public = number
    http_admin  = number
    websocket   = number
  })
  default = {
    http_public = 9080
    http_admin  = 9081
    websocket   = 9002
  }
}
