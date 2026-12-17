# Etap 1: Budowanie aplikacji (context: root repozytorium)
FROM eclipse-temurin:25-jdk-alpine AS builder
WORKDIR /app

# Kopiujemy pliki wrappera i konfigurację Mavena, aby zcache'ować zależności
COPY backend/mvnw .
COPY backend/.mvn .mvn
COPY backend/pom.xml .
RUN chmod +x mvnw && ./mvnw dependency:go-offline -B

# Kopiujemy kod źródłowy i budujemy paczkę (z pominięciem testów jednostkowych w tym kroku)
COPY backend/src src
RUN ./mvnw clean package -DskipTests

# Etap 2: Obraz uruchomieniowy (Ubuntu/glibc wymagane przez natywną bibliotekę ONNX Runtime)
FROM eclipse-temurin:25-jre-noble
WORKDIR /app

# Uruchamianie z uprawnieniami zwykłego użytkownika (bezpieczeństwo)
RUN groupadd -r appgroup && useradd -r -g appgroup appuser

COPY --chown=appuser:appgroup --from=builder /app/target/*-SNAPSHOT.jar app.jar
COPY --chown=appuser:appgroup ml/models/delay_model.onnx /app/models/delay_model.onnx

USER appuser

ENV SPRING_PROFILES_ACTIVE=dev
ENV ML_DELAY_MODEL_ENABLED=true
ENV ML_DELAY_MODEL_PATH=/app/models/delay_model.onnx

EXPOSE 8080
ENTRYPOINT ["java", "-jar", "app.jar"]
