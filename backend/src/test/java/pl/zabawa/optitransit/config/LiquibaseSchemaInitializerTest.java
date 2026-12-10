package pl.zabawa.optitransit.config;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.jdbc.core.JdbcTemplate;

import static org.junit.jupiter.api.Assertions.assertEquals;

@SpringBootTest(properties = {
        "spring.datasource.url=jdbc:h2:mem:liquibase_schema_test;DB_CLOSE_DELAY=-1;MODE=PostgreSQL;DATABASE_TO_LOWER=TRUE",
        "spring.datasource.driver-class-name=org.h2.Driver",
        "spring.datasource.username=sa",
        "spring.datasource.password=",
        "spring.jpa.hibernate.ddl-auto=none",
        "spring.liquibase.enabled=true",
        "spring.liquibase.change-log=classpath:db/changelog/db.changelog-master.xml",
        "spring.liquibase.default-schema=backend",
        "spring.liquibase.liquibase-schema=backend"
})
class LiquibaseSchemaInitializerTest {

    @Autowired
    private JdbcTemplate jdbcTemplate;

    @Test
    void shouldCreateBackendSchemaAndRunLiquibaseMigrationsInsideIt() {
        Integer appStatusTableCount = jdbcTemplate.queryForObject(
                "SELECT COUNT(*) FROM information_schema.tables WHERE LOWER(table_schema) = 'backend' AND LOWER(table_name) = 'app_status'",
                Integer.class
        );
        Integer changelogTableCount = jdbcTemplate.queryForObject(
                "SELECT COUNT(*) FROM information_schema.tables WHERE LOWER(table_schema) = 'backend' AND LOWER(table_name) = 'databasechangelog'",
                Integer.class
        );

        Integer publicAppStatusCount = jdbcTemplate.queryForObject(
                "SELECT COUNT(*) FROM information_schema.tables WHERE LOWER(table_schema) = 'public' AND LOWER(table_name) = 'app_status'",
                Integer.class
        );

        assertEquals(1, appStatusTableCount);
        assertEquals(1, changelogTableCount);
        assertEquals(0, publicAppStatusCount);
    }
}
