package pl.zabawa.optitransit.config;

import lombok.extern.slf4j.Slf4j;
import org.springframework.beans.BeansException;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.beans.factory.config.BeanPostProcessor;
import org.springframework.boot.autoconfigure.condition.ConditionalOnProperty;
import org.springframework.stereotype.Component;

import javax.sql.DataSource;
import java.sql.Connection;
import java.sql.Statement;
import java.util.regex.Pattern;

/**
 * Ensures the dedicated Liquibase schema (default: "backend") exists before Liquibase initializes.
 */
@Slf4j
@Component
@ConditionalOnProperty(name = "spring.liquibase.enabled", havingValue = "true")
public class LiquibaseSchemaInitializer implements BeanPostProcessor {

    private static final Pattern SAFE_SCHEMA_NAME = Pattern.compile("^[a-zA-Z_][a-zA-Z0-9_]*$");

    @Value("${spring.liquibase.default-schema:backend}")
    private String defaultSchema;

    @Override
    public Object postProcessAfterInitialization(Object bean, String beanName) throws BeansException {
        if (bean instanceof DataSource dataSource && defaultSchema != null && !defaultSchema.isBlank()) {
            String schema = defaultSchema.trim();
            if (!SAFE_SCHEMA_NAME.matcher(schema).matches()) {
                throw new IllegalArgumentException("Invalid Liquibase schema name: " + schema);
            }
            if (!"public".equalsIgnoreCase(schema)) {
                try (Connection connection = dataSource.getConnection();
                     Statement statement = connection.createStatement()) {
                    statement.execute("CREATE SCHEMA IF NOT EXISTS " + schema);
                    log.info("Ensured database schema '{}' exists for Liquibase.", schema);
                } catch (Exception ex) {
                    throw new IllegalStateException("Failed to initialize database schema '" + schema + "'", ex);
                }
            }
        }
        return bean;
    }
}
